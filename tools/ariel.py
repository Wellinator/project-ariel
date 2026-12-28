#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - the command line (Windows, Linux, macOS; Python 3.8+, standard library only).

    ariel                      a numbered menu (an interactive terminal only)

  Use the console
    ariel run                  the console: the launcher with your titles
    ariel run demo             the launcher with the Triangle and the Cube only
    ariel run <sample>         one sample alone on screen: hello, triangle, cube, cubes

  Develop
    ariel build [area]         build in the container (every area with no argument)
    ariel check                every CPU check, no board
    ariel test                 list the plans: "runs on its own" and "needs you"
    ariel test <plan> [case ...]   run a plan, or only these cases
    ariel test --auto          every plan that runs on its own
    ariel report [run]         the latest report: colour summary, clipboard, junit.xml
    ariel dev [command ...]    a shell or a command in the container (--mesa: ariel-mesa)

  The board
    ariel status [--wait]      connection, versions, the commits on the board; --wait: until it answers
    ariel ssh                  a terminal on the board
    ariel desktop              give the board its graphical session back
    ariel logs                 the kernel log of the boot that froze, and the devcoredump
    ariel off                  power off and confirm it stopped
    ariel sync [file]          ArielOS on the pendrive replaced by the last system built
                               (ariel-update on the board); --reboot
    ariel update               build ArielOS from this folder, then sync it; --reboot
    ariel hot                  ariel-run from this folder swapped on the running ArielOS, no image,
                               until its next boot; --no-build, --restore
    ariel hot --launcher       the launcher instead, then ended so PID 1 starts the new one (no
                               title may run); --no-build, --restore
    ariel log                  the launcher log of the board running ArielOS, live, to
                               private/logs/board-<time>.log until Ctrl+C; --out FILE
    ariel frame <sock>         the shown frame of a running ariel-run --pad-control (its socket,
                               /tmp/ariel-ctl-<pid>/sock) to a PNG in private/frames/nav/<run>/,
                               a line in its route.txt, the last 5 runs kept; --note TEXT,
                               --scale WxH (480x270), --run NAME, --runner PATH

  Options: --board user@host, --no-upload, --keep-going, --no-visual, --lead N, --ci,
  --no-clipboard, --no-color.  The board's address: ARIEL_BC_* in .env (.env.example).
  Exit codes: 0 passed, 1 failed, 2 usage or configuration, 3 the board does not answer,
  4 the board stopped answering during a run.  The plan: tools/PROPOSAL-cli.md.
"""

import argparse
import hashlib
import io
import json
import os
import platform
import posixpath
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import threading
import time
import xml.etree.ElementTree as ET
from datetime import datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CAPTURES = ROOT / "captures"
PLANS = ROOT / "tests" / "plans"

EXIT_OK, EXIT_FAIL, EXIT_USAGE, EXIT_OFFLINE, EXIT_DROPPED = 0, 1, 2, 3, 4

# The folder each plan builds: a plan named <area> or <area>-<variant> (tests/plans/) builds its
# area's folder; an area not listed builds the top-level folder of that name (system, tools).
PLAN_DIRS = {
    "hello": "samples/hello",
    "core": "tests/core",
    "compute": "tests/compute",
    "graphics": "tests/graphics",
    "perf": "tests/perf",
    "agc": "tests/agc",
    "loader": "tests/loader",
    "radv": "tools/radv-compare",
    "shell": "shell",
}
# `ariel build` with no argument: every folder with a Makefile, the SDK first.
BUILD_ALL = ["sdk", "samples/hello", "tests/core", "tests/compute", "tests/graphics", "tests/perf",
             "tests/agc", "tests/loader", "system", "shell", "tools/radv-compare"]

# `ariel run <what>`: names for existing plan cases; the plans stay the only source of commands.
RUN_SHORTCUTS = {
    "": ("shell-kms", "launcher-play", "the console: the launcher with your titles"),
    "demo": ("shell-kms", "launcher", "the launcher with the Triangle and the Cube only"),
    "hello": ("hello", "full", "the PM4 hello world"),
    "triangle": ("graphics-kms", "tri-kms", "the triangle"),
    "cube": ("graphics-kms", "cube-kms", "the textured cube with depth"),
    "cubes": ("perf-kms", "cubes-kms-4096", "4096 instanced cubes"),
}

# `ariel check`: the CPU checks, by container. Each entry: (label, shell command in /work).
CHECKS_DEV = [(f"make -C {d} check", f"make -s -C {d} check") for d in
              ["sdk", "system", "shell", "tests/agc", "tests/graphics", "tests/loader", "tests/perf",
               "tools/radv-compare"]] + [("make -C tools/fontc test", "make -s -C tools/fontc test")]
CHECKS_MESA = [("make -C tools/shaderc test", "make -s -C tools/shaderc test"),
               ("make -C tools/shaderc radv-cmp", "make -s -C tools/shaderc radv-cmp"),
               ("make -C tools/texc test", "make -s -C tools/texc test")]
MESA_IMAGE_DEFAULT = "ariel-mesa:26.2.6-f44"

SSH_BASE = ["-o", "ConnectTimeout=5", "-o", "ServerAliveInterval=5", "-o", "ServerAliveCountMax=3"]

# `ariel sync` / `ariel update`: ArielOS (os/README/boot-system.md, "Updating the system without writing the pendrive").
OS_DIR = ROOT / "os"
OS_VERSION_FILE = OS_DIR / "br2-external" / "board" / "arielos" / "rootfs-overlay" / "etc" / "arielos-version"
OS_LOGIN_FILE = OS_VERSION_FILE.with_name("arielos-login")   # one line: <user> <password>
# The remote script's own exit codes, beside ariel-update's (0 swapped, 1 refused, 2 usage).
UPDATE_NOT_ARIELOS, UPDATE_NO_ROOM, UPDATE_STOPPED = 90, 91, 94     # 94: refused here, nothing sent
# The board booted in ArielOS (the project's Buildroot image, os/): busybox sh, no bash, python3,
# sudo or journal. Its programs are built with the image's own cross toolchain (the Buildroot
# output os/build.sh keeps in this worktree's build volume, os_build_volume), so they link against
# the image's glibc, not ariel-dev's newer one. One SSH read tells the systems apart (board_system).
OS_BUILDER_IMAGE = "ariel-os-builder:2025.02.19"
OS_OUT = "/build/arielos"
OS_TRIPLE = "x86_64-buildroot-linux-gnu"
OS_RUNNER = "tools/remote/ariel-run-os.sh"
SYSTEM_PROBE = ('. /etc/os-release 2>/dev/null; echo "id=$ID"; '
                '[ -e /etc/arielos-login ] && echo arielos=1 || echo arielos=0')


class Fail(Exception):
    """Stop with a message and an exit code."""

    def __init__(self, msg, code=EXIT_FAIL):
        super().__init__(msg)
        self.code = code


# ---------------------------------------------------------------- settings (.env)

def load_env(root, environ=None):
    """Read <root>/.env (KEY=VALUE, '#' comments, optional quotes) into environ; values already
    set win. Returns True when the file exists."""
    environ = os.environ if environ is None else environ
    f = Path(root) / ".env"
    if not f.is_file():
        return False
    for line in f.read_text(encoding="utf-8", errors="replace").splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        m = re.match(r"^([A-Za-z_][A-Za-z0-9_]*)\s*=\s*(.*)$", line)
        if not m:
            continue
        key, val = m.group(1), m.group(2).strip()
        if len(val) >= 2 and val[0] == val[-1] and val[0] in "\"'":
            val = val[1:-1]
        if not environ.get(key):
            environ[key] = val
    return True


def load_first_env(roots, environ=None):
    """Read the .env of the first folder that has one; that folder, or None. The .env is local
    and not versioned, so a worktree made later has none: the board is the same, and the one
    written in another worktree of the repository serves (this folder's own comes first)."""
    for r in roots:
        if load_env(r, environ):
            return Path(r)
    return None


def env(name, environ=None):
    """An environment value, None when unset or empty (an empty line in .env means 'not set')."""
    v = (os.environ if environ is None else environ).get(name, "")
    return v or None


def resolve_target(board=None, environ=None):
    """(target, where it came from, ssh options). Precedence: --board > ARIEL_BC_* (process, then
    .env) > the "bc250" alias in ~/.ssh/config."""
    opts = list(SSH_BASE)
    if board:
        target, source = board, "--board"
    elif env("ARIEL_BC_HOST", environ):
        user = env("ARIEL_BC_USER", environ)
        host = env("ARIEL_BC_HOST", environ)
        target, source = (f"{user}@{host}" if user else host), "ARIEL_BC_HOST"
    else:
        target, source = "bc250", "ssh config alias (ARIEL_BC_HOST not set)"
    # One address answers with two systems (Bazzite as the author's user, ArielOS as "ariel"),
    # each with its own host key: known_hosts keeps one entry per user@host, so a reboot into the
    # other system is not a "host identification has changed" refusal. The first contact of each
    # is accepted once by hand (ariel ssh); a later change is still refused.
    if "@" in target:
        u, h = target.rsplit("@", 1)
        opts += ["-o", f"HostKeyAlias={h}.{u}"]
    # "-o Port=" and "-o IdentityFile=" work for both ssh and scp (unlike -p / -P)
    if env("ARIEL_BC_PORT", environ):
        opts += ["-o", f"Port={env('ARIEL_BC_PORT', environ)}"]
    if env("ARIEL_BC_KEY", environ):
        key = os.path.expanduser(env("ARIEL_BC_KEY", environ))
        opts += ["-o", f"IdentityFile={key}", "-o", "IdentitiesOnly=yes"]
    return target, source, opts


# ---------------------------------------------------------------- the system update

def os_login(login_file=None):
    """(user, password) of the image's default login, from the one place that holds it."""
    f = Path(login_file or OS_LOGIN_FILE)
    parts = f.read_text(encoding="utf-8").split() if f.is_file() else []
    if len(parts) != 2:
        raise Fail(f"{f}: expected one line '<user> <password>'", EXIT_USAGE)
    return parts[0], parts[1]


def image_target(board=None, environ=None, user="ariel", batch=False):
    """(target, ssh options) for the board running ArielOS. The same address as resolve_target,
    but the image's own user (ARIEL_BC_USER is Bazzite's), and so the host key entry of that
    user@host (HostKeyAlias <host>.<user>, as resolve_target gives every user@host): the image
    and Bazzite answer on one address with two host keys, and `ariel test` on ArielOS uses the
    same entry. The first contact is accepted; a changed key is still refused. The key of
    ARIEL_BC_KEY first, then the password."""
    if board:
        target = board if "@" in board else f"{user}@{board}"
    else:
        target = f"{user}@{env('ARIEL_BC_HOST', environ) or 'bc250'}"
    _, _, opts = resolve_target(target, environ)
    opts += ["-o", "PreferredAuthentications=publickey,password", "-o", "NumberOfPasswordPrompts=1",
             "-o", "StrictHostKeyChecking=accept-new"]
    if batch:
        opts += ["-o", "BatchMode=yes"]
    return target, opts


def worktree_roots(root=None):
    """This folder, then the repository's other worktrees (git worktree list): the image is built
    in one folder (os/ work is done on main) and `ariel sync` may run in another."""
    root = Path(root or ROOT)
    roots = [root]
    try:
        out = subprocess.run(["git", "-C", str(root), "worktree", "list", "--porcelain"],
                             capture_output=True, text=True, encoding="utf-8", errors="replace").stdout
    except OSError:
        out = ""
    for line in out.splitlines():
        if line.startswith("worktree "):
            p = Path(line[len("worktree "):])
            if p.is_dir() and not any(p.resolve() == r.resolve() for r in roots):
                roots.append(p)
    return roots


def latest_system_file(roots):
    """The last system built: the newest os/out/arielos-*.efi (by its write time) of the folders
    given, or None."""
    found = [f for r in roots for f in (Path(r) / "os" / "out").glob("arielos-*.efi") if f.is_file()]
    return max(found, key=lambda f: f.stat().st_mtime) if found else None


def update_file_facts(path):
    """(size, sha256) of a system file to send. Refuses here what ariel-update would refuse on the
    board (no "MZ"), and a file that does not match the .sha256 the build left beside it."""
    path = Path(path)
    if not path.is_file():
        raise Fail(f"no file {path}", EXIT_USAGE)
    h, size = hashlib.sha256(), 0
    with open(path, "rb") as f:
        block = f.read(2)
        if block != b"MZ":
            raise Fail(f"{path} is not an EFI program (no MZ at its start): the system is the "
                       "arielos-<version>.efi of the build, not the .img", EXIT_USAGE)
        while block:
            h.update(block)
            size += len(block)
            block = f.read(1 << 20)
    sha = h.hexdigest()
    side = path.with_name(path.name + ".sha256")
    if side.is_file():
        want = (side.read_text(encoding="utf-8", errors="replace").split() or [""])[0].lower()
        if want != sha:
            raise Fail(f"{path} hashes to {sha}, not to the {want} of {side.name}: build again",
                       EXIT_USAGE)
    return size, sha


# The fonts the system reads from the boot partition (sdk/PROPOSAL-font.md, Amendment 1): os/build.sh leaves
# their list beside the system file (arielos-<version>.fonts, sha256sum's format) and the files in fonts/.
BOOT_FONTS = OS_VERSION_FILE.parents[1] / "usr" / "lib" / "arielos" / "boot-fonts"
BOOT_FONT_LINE = "ARIEL-UPDATE: font on the boot partition:"


def boot_fonts(efi):
    """[(name, sha256)] of the list beside a system file; [] when there is none (built before it)."""
    side = Path(efi).with_suffix(".fonts")
    if not side.is_file():
        return []
    rows = [l.split() for l in side.read_text(encoding="utf-8", errors="replace").splitlines() if l.strip()]
    if not rows or not all(len(r) == 2 and re.match(r"^[0-9a-f]{64}$", r[0])
                           and re.match(r"^[A-Za-z0-9_-]+\.tt[cf]$", r[1]) for r in rows):
        raise Fail(f"{side} is not a list of fonts: build again", EXIT_USAGE)
    return [(name, sha) for sha, name in rows]


def update_tar(efi, fonts, said):
    """What `ariel sync` sends when the system file has a list of fonts: a tar of the system file, the list,
    the fonts the board did not say it has (its lines, said) and the boot-fonts program."""
    have = {tuple(l[len(BOOT_FONT_LINE):].split()[:2]) for l in said if l.startswith(BOOT_FONT_LINE)}
    out = [(efi.name, efi.read_bytes()), (efi.stem + ".fonts", efi.with_suffix(".fonts").read_bytes()),
           ("boot-fonts", BOOT_FONTS.read_bytes().replace(b"\r\n", b"\n"))]
    for name, sha in fonts:
        if (sha, name) in have:
            continue
        f = efi.parent / "fonts" / name
        data = f.read_bytes() if f.is_file() else b""
        if hashlib.sha256(data).hexdigest() != sha:
            raise Fail(f"the board needs the font {name}, and {f} is missing or not the one listed: build again "
                       "(nothing was sent; the board is as it was)", EXIT_USAGE)
        out.append((f"fonts/{name}", data))
    return hot_tar([(name, data, None) for name, data in out])


def update_remote_script(name, sha, reboot=False, fonts_for=None):
    """What the board runs, the file on its stdin: one SSH session, so at most one password. The
    board first says its image's commit (/etc/arielos-commit), then the ready line, then waits for
    one line on stdin: 'go' before the file; anything else (the forward check refused, or stdin
    closed) ends it with exit 94 and nothing received. The file goes to /tmp (RAM), then
    ariel-update checks the hash and swaps (its exit code is kept). No quote character in it: the
    string crosses the local argv and the board's shell as it is. sh's read takes a pipe one byte
    at a time, so cat gets the file whole.
    fonts_for (the system file's size, when it has a list of fonts): the stdin is update_tar's instead,
    unpacked in RAM. Before the ready line the board also says which fonts its boot partition holds, with
    their hashes, read with the partition mounted read only. A system older than boot-fonts runs the one sent, before its
    own ariel-update; a newer one's ariel-update runs its own. When the fonts do not get there the system is
    not replaced."""
    if not re.match(r"^[A-Za-z0-9._-]+$", name) or not re.match(r"^[0-9a-f]{64}$", sha):
        raise Fail(f"not a file name and a SHA-256: {name} {sha}", EXIT_USAGE)
    if fonts_for is None:
        look = ""
        take = f"cat > /tmp/{name} || {{ rm -f /tmp/{name}; exit {UPDATE_NO_ROOM}; }}; "
        file = gone = f"/tmp/{name}"
    else:
        gone, m = "/tmp/ariel-update.d", "/run/ariel/fonts-look"
        file = f"{gone}/{name}"
        # the session dropped meanwhile: the mount would stay and refuse every later update
        look = (f"look_end() {{ trap - HUP INT PIPE TERM; umount {m} 2>/dev/null; exit 1; }}; trap look_end HUP INT PIPE TERM; "
                f"mkdir -p {m}; if mount -t vfat -o ro $(cat /run/ariel/esp-dev) {m}; then for f in {m}/ARIEL/fonts/*; do "
                f"if [ -f $f ]; then set -- $(sha256sum $f); echo {BOOT_FONT_LINE} $1 ${{f##*/}}; fi; done; umount {m}; fi; "
                "trap - HUP INT PIPE TERM; ")
        take = (f"rm -rf {gone}; mkdir {gone}; tar -xf - -C {gone} || {{ rm -rf {gone}; exit {UPDATE_NO_ROOM}; }}; "
                f"if [ ! -f /usr/lib/arielos/boot-fonts ]; then sh {gone}/boot-fonts {gone}/{Path(name).stem}.fonts {fonts_for} "
                f"|| {{ rm -rf {gone}; exit 1; }}; fi; ")
    return (f"command -v ariel-update >/dev/null 2>&1 || exit {UPDATE_NOT_ARIELOS}; "
            f"if test -f {IMAGE_STAMP}; then echo {BOARD_COMMIT_LINE} $(head -n 1 {IMAGE_STAMP}); "
            f"else echo {BOARD_COMMIT_NONE}; fi; "
            f"{look}"
            "echo ARIEL-UPDATE: the running system is $(cat /etc/arielos-version 2>/dev/null); "
            f"read go; test x$go = xgo || exit {UPDATE_STOPPED}; "
            f"{take}"
            f"ariel-update {'--reboot ' if reboot else ''}{file} {sha}; rc=$?; "
            f"rm -rf {gone}; exit $rc")


# The board only moves forward (docs/DECISIONS.md 2026-12-17, step B): `ariel sync` and `ariel
# update` install an image only when its commit (the .commit os/build.sh leaves beside it)
# contains the board's (/etc/arielos-commit, read in the same SSH session). --force is the only
# way past a refusal. A board with no stamp (an image built before step A) is accepted with a
# warning; that exception ends once every board image is stamped.
BOARD_COMMIT_LINE = "ARIEL-UPDATE: board commit:"
BOARD_COMMIT_NONE = "ARIEL-UPDATE: board commit missing"


def image_commit_stamp(efi):
    """The describe name in the stamp beside a system file (os/out/arielos-<v>.commit beside
    arielos-<v>.efi): its first line, "" when the stamp is empty, None when there is none."""
    side = Path(efi).with_suffix(".commit")
    if not side.is_file():
        return None
    lines = side.read_text(encoding="utf-8", errors="replace").splitlines()
    return lines[0].strip() if lines else ""


def board_commit_said(said):
    """The board's commit from its script's lines: (True, name) when stamped ("" when the stamp is
    empty), (False, None) when it has no /etc/arielos-commit, (True, None) when no line said it."""
    for line in said:
        if line.strip() == BOARD_COMMIT_NONE:
            return False, None
        if line.startswith(BOARD_COMMIT_LINE):
            return True, line[len(BOARD_COMMIT_LINE):].strip()
    return True, None


def unknown_commit(name, repo):
    """describe_to_commit's reason when git ran and the repository does not have the commit."""
    return f"{name} is no commit known to the repository at {repo}"


def describe_to_commit(name, repo):
    """(full hash, None) of a `git describe --always --dirty` name in the repository holding the
    folder repo (-dirty dropped; tag-N-g<hash> by its hash; a bare hash or a tag as it is), or
    (None, why)."""
    base = name[:-len("-dirty")] if name.endswith("-dirty") else name
    m = re.search(r"-g([0-9a-f]{4,64})$", base)
    # the whole name first: a tag that itself ends in -g<hex> (e.g. rel-ge8da) is that tag, not a hash
    refs = [base] + ([m.group(1)] if m else [])
    for ref in refs:
        try:
            r = subprocess.run(["git", "-C", str(repo), "rev-parse", "--verify", "--quiet", f"{ref}^{{commit}}"],
                               capture_output=True, text=True, encoding="utf-8", errors="replace")
        except OSError as e:
            return None, f"git could not run ({e})"
        out = r.stdout.strip()
        if not r.returncode and re.fullmatch(r"[0-9a-f]{40,64}", out):
            return out, None
    return None, unknown_commit(name, repo)


def shown_commits(lines):
    """Up to 5 '<short hash> <subject>' lines joined by '; ', the rest counted."""
    return "; ".join(lines[:5]) + (f"; and {len(lines) - 5} more" if len(lines) > 5 else "")


def landed_on_main(repo, commits):
    """The commits (full hashes) reachable from the repository's main branch, i.e. landed (worktrees
    share refs, so main is seen from any of them): (set, None), or (None, why) when there is no main
    branch or git failed. One git rev-list --no-merges --stdin ^refs/heads/main names those that
    did not land."""
    try:
        r = subprocess.run(["git", "-C", str(repo), "rev-parse", "--verify", "--quiet", "refs/heads/main^{commit}"],
                           capture_output=True, text=True, encoding="utf-8", errors="replace")
        if r.returncode:
            return None, (f"the repository at {repo} has no main branch, so there is no way to tell "
                          "which of them landed")
        r = subprocess.run(["git", "-C", str(repo), "rev-list", "--no-merges", "--stdin", "^refs/heads/main"],
                           input="".join(c + "\n" for c in commits),
                           capture_output=True, text=True, encoding="utf-8", errors="replace")
    except OSError as e:
        return None, f"git could not run ({e})"
    if r.returncode:
        return None, f"git rev-list failed (exit {r.returncode}): {r.stderr.strip()}"
    return set(commits) - set(r.stdout.split()), None


def forward_refusal(board, image, repo):
    """Whether the image (its describe name; None: no stamp beside it) may replace the board's
    (None: the board has no stamp, accepted), judged in the repository holding the folder repo
    (the image's): (why, None) when it may not; (None, dropped) when it may, dropped the lines
    ('<short hash> <subject>') of the board's commits the image leaves out because they never
    landed on main. The image must be clean and contain every non-merge commit the board ran that
    landed on main (git merge-base --is-ancestor first; else the commits of git log --no-merges
    <board> --not <image> reachable from main, landed_on_main): what landed is never lost (a fix
    once went back that way, 2026-12-16), while a batch whose track failed (its commits never land)
    goes back to main's image. The same commit is accepted: a re-sync. No main branch refuses.
    A refusal lists up to 5 landed commits it lacks (short hash, subject), the rest counted."""
    if image is None:
        return "no commit stamp beside the image (os/out/arielos-<version>.commit)", None
    if not COMMIT_RE.match(image):
        return "the image's commit stamp holds no commit name", None
    if image.endswith("-dirty"):
        return "the image was built from a tree with uncommitted changes (-dirty)", None
    if board is None:
        return None, []
    if not COMMIT_RE.match(board):
        return f"the board's {IMAGE_STAMP} holds no commit name", None
    new, why = describe_to_commit(image, repo)
    if why:
        return why, None
    old, why = describe_to_commit(board, repo)
    if why == unknown_commit(board, repo):
        why += (" (the board's commit: from another copy, or from a history that was restarted; if this "
                "image is really the newer one, use --force, otherwise update this copy first)")
    if why:
        return why, None
    try:
        r = subprocess.run(["git", "-C", str(repo), "merge-base", "--is-ancestor", old, new],
                           capture_output=True, text=True, encoding="utf-8", errors="replace")
    except OSError as e:
        return f"git could not run ({e})", None
    if r.returncode == 0:
        return None, []                            # fast path: the board's commit is an ancestor
    if r.returncode != 1:
        return f"git merge-base failed (exit {r.returncode}): {r.stderr.strip()}", None
    # Not an ancestor: the board's non-merge commits the image lacks. Those that landed on main
    # refuse; the others (a failed or unfinished track's, a board/<date> batch's) are dropped.
    try:
        r = subprocess.run(["git", "-C", str(repo), "log", "--no-merges", "--format=%H %h %s", old, "--not", new],
                           capture_output=True, text=True, encoding="utf-8", errors="replace")
    except OSError as e:
        return f"git could not run ({e})", None
    if r.returncode:
        return f"git log failed (exit {r.returncode}): {r.stderr.strip()}", None
    missing = [l.split(" ", 1) for l in r.stdout.splitlines() if l.strip()]
    if not missing:
        return None, []
    landed, why = landed_on_main(repo, [full for full, _ in missing])
    if why:
        return f"the image lacks {len(missing)} commit(s) the board ran and {why}", None
    lost = [line for full, line in missing if full in landed]
    if lost:
        return (f"the image lacks {len(lost)} commit(s) the board ran that landed on main (it is older "
                f"than them, or on a branch without them): {shown_commits(lost)}"), None
    return None, [line for _, line in missing]


def tree_commit(root):
    """The folder's `git describe --always --dirty`, or None."""
    try:
        r = subprocess.run(["git", "-C", str(root), "describe", "--always", "--dirty"],
                           capture_output=True, text=True, encoding="utf-8", errors="replace")
    except OSError:
        return None
    return r.stdout.strip() if r.returncode == 0 else None


# `ariel hot`: ariel-run swapped on the running board (os/README/board.md, "Hot swap of ariel-run").
HOT_DIR = OS_DIR / "out" / "hot"
HOT_FILES = ("ariel-run", "nid_names.tsv")
HOT_OPTIONS = "title-options"                  # the titles' option files, a set that may grow: "title-options/<name>.json"
HOT_NAME_RE = re.compile(rf"^{HOT_OPTIONS}/[A-Za-z0-9_-]+\.json$")
HOT_TITLE_RUNNING, HOT_NOT_ARIELOS = 92, 93


HOT_BOARD_DIR = "/system/ariel/system"       # the package ariel-run's folder (ariel-run.mk)
HOT_ORIG = "/tmp/ariel-hot-orig"               # the image's files, kept before the first swap
HOT_STAMP = "/tmp/ariel-hot-commit"            # the commit swapped in (the image's: no file)
HOT_RESTORED = "ARIEL-HOT: restored: the image files"
HOT_RESTORED_PART = f"ARIEL-HOT: restored: the image program and names, {HOT_OPTIONS} left as it is"


def hot_remote_script(shas=None, commit="unknown", options=()):
    """What the board runs for `ariel hot`, a tar of HOT_FILES and the option files on its stdin (shas:
    their SHA-256 in that order; options: the option files' names, "title-options/..."; commit: the
    build's `git describe`), or with shas None the image's own files put back. ArielOS's root file system is the initramfs, in RAM: the swap lasts until the next boot,
    which brings the image's files back. The launcher starts HOT_BOARD_DIR/ariel-run for every
    title, so the next title takes the new one; nothing is swapped while a title runs.
    - Every step is checked (set -e; each failure path exits non-zero before any "done").
    - The files are staged in HOT_BOARD_DIR/.hot-new, on the root file system itself (/tmp is a
      separate tmpfs, os/init/init.c), so each one is renamed into place: a title starting
      meanwhile gets the old or the new file whole.
    - The image's files are copied to HOT_ORIG.tmp and renamed to HOT_ORIG (one file system),
      so HOT_ORIG is whole or absent; a later swap never replaces it. The restore deletes it only
      after both files are back and hash to it.
    - The option files' folder is swapped and restored as a whole, so none of another build stays; an
      image with no such folder (before 2026-12-28) has an empty one in HOT_ORIG, and none again after the restore.
    - A HOT_ORIG with no such folder was made by an older tool: what the image had is not known, so the restore
      leaves the folder in place, says so, and keeps HOT_ORIG (a new copy would take that folder for the image's).
    - The board prints the SHA-256 of what is in place at the end; cmd_hot compares them
      (hot_verdict). It prints the commit swapped in before (HOT_STAMP) when there was one.
    No quote character: the string crosses the local argv and the board's shell."""
    if shas is not None and (len(shas) != len(HOT_FILES) + len(options) or not all(HOT_NAME_RE.match(n) for n in options)
                             or not all(re.match(r"^[0-9a-f]{64}$", s) for s in shas)):
        raise Fail(f"not {len(HOT_FILES) + len(options)} files' names and SHA-256 values: {options} {shas}", EXIT_USAGE)
    if not re.match(r"^[0-9A-Za-z._-]{1,64}$", commit):
        raise Fail(f"not a commit name: {commit}", EXIT_USAGE)
    d, o, n = HOT_BOARD_DIR, HOT_ORIG, f"{HOT_BOARD_DIR}/.hot-new"
    places = {"ariel-run": f"{d}/ariel-run", "nid_names.tsv": f"{d}/libs/nid_names.tsv"}
    head = ["set -e",
            f"[ -f {d}/ariel-run ] || exit {HOT_NOT_ARIELOS}",
            f"if pidof ariel-run >/dev/null; then echo ARIEL-HOT: a title is running; exit {HOT_TITLE_RUNNING}; fi",
            f"if [ -f {HOT_STAMP} ]; then echo ARIEL-HOT: swapped in before: $(cat {HOT_STAMP}); fi"]
    final = [f"set -- $(sha256sum {places[f]}); echo ARIEL-HOT: in place: {f} $1" for f in HOT_FILES]
    od = f"{d}/{HOT_OPTIONS}"
    final += [f"for f in {od}/*; do if [ -f $f ]; then set -- $(sha256sum $f); "
              f"echo ARIEL-HOT: in place: {HOT_OPTIONS}/${{f##*/}} $1; fi; done"]
    # the folder at {0} put in place: beside it first, then two renames
    folder = f"rm -rf {od}.old; if [ -d {od} ]; then mv {od} {od}.old; fi; if [ -d {{0}} ]; then mv {{0}} {od}; fi; rm -rf {od}.old"
    if shas is None:
        back = []
        for f in HOT_FILES:
            back += [f"cp -p {o}/{f} {places[f]}.hot",
                     f"set -- $(sha256sum {o}/{f}); want=$1; set -- $(sha256sum {places[f]}.hot); "
                     f"[ $1 = $want ] || {{ echo ARIEL-HOT: {f} copied wrong; rm -f {places[f]}.hot; exit 1; }}",
                     f"mv {places[f]}.hot {places[f]}"]
        back += [f"if [ -d {o}/{HOT_OPTIONS} ]; then rm -rf {od}.hot; cp -rp {o}/{HOT_OPTIONS} {od}.hot; "
                 f"for f in {o}/{HOT_OPTIONS}/*; do if [ -f $f ]; then cmp $f {od}.hot/${{f##*/}} || exit 1; fi; done; "
                 f"rmdir {od}.hot 2>/dev/null || true; {folder.format(f'{od}.hot')}; fi"]
        return "; ".join(head + [
            f"if [ ! -d {o} ]; then echo ARIEL-HOT: nothing to restore: the image files are in place; exit 0; fi",
            *back, *final,
            f"rm -f {HOT_STAMP}",
            f"if [ -d {o}/{HOT_OPTIONS} ]; then rm -rf {o}; echo {HOT_RESTORED}; else echo {HOT_RESTORED_PART}; fi"])
    checks = [f"set -- $(sha256sum {n}/{f}); [ $1 = {s} ] || {{ echo ARIEL-HOT: {f} arrived with SHA-256 $1, "
              f"not {s}; rm -rf {n}; exit 1; }}" for f, s in zip([*HOT_FILES, *options], shas)]
    return "; ".join(head + [
        "echo ARIEL-HOT: ready",
        f"rm -rf {n}; mkdir -p {n}",
        f"tar -xf - -C {n} || {{ rm -rf {n}; exit {UPDATE_NO_ROOM}; }}",
        *checks,
        f"if [ ! -d {o} ]; then rm -rf {o}.tmp; mkdir -p {o}.tmp; {{ cp -p {d}/ariel-run {d}/libs/nid_names.tsv {o}.tmp/ && "
        f"if [ -d {od} ]; then cp -rp {od} {o}.tmp/; else mkdir {o}.tmp/{HOT_OPTIONS}; fi; }} || {{ rm -rf {o}.tmp {n}; exit {UPDATE_NO_ROOM}; }}; mv {o}.tmp {o}; fi",
        f"chmod 755 {n}/ariel-run",
        *[f"mv {n}/{f} {places[f]}" for f in HOT_FILES], folder.format(f"{n}/{HOT_OPTIONS}"),
        f"rm -rf {n}",
        f"echo {commit} > {HOT_STAMP}",
        *final,
        f"echo ARIEL-HOT: done: {commit}, until the next boot"])


# `ariel hot --launcher`: the launcher swapped on the running board (os/README/board.md, "Hot swap
# of the launcher"). Its own state beside ariel-run's: a restore of one never touches the other.
HOT_LAUNCHER_DIR = HOT_DIR / "launcher"        # os/build.sh hot-launcher's output
HOT_LAUNCHER_FILE = "ariel_launcher"
HOT_LAUNCHER = "/system/ariel/shell/ariel_launcher"   # package ariel-launcher; os/init/init.c L_DIR, L_PROG
HOT_L_ORIG = "/tmp/ariel-hot-launcher-orig"            # the image's launcher, kept before the first swap
HOT_L_STAMP = "/tmp/ariel-hot-launcher-commit"         # the commit swapped in (the image's: no file)
HOT_L_PID = "/run/ariel/launcher.pid"                  # written by PID 1 at each start (init.c L_PID)
HOT_L_TEST = "/run/ariel/launcher-test"                # PID 1 runs the test stand-in (init.c L_TEST)
HOT_L_INIT_LOG = "/run/ariel/init.log"                 # PID 1's markers (init.c LOG)
HOT_L_TITLES = ("ariel-run", "tri_kms", "cube_kms")    # what the image's titles.conf starts
HOT_L_END_S, HOT_L_START_S, HOT_L_STAY_S = 10, 10, 3   # waits on the board, in seconds (below)
HOT_NO_LAUNCHER, HOT_NO_RESTART = 94, 95


def hot_launcher_script(sha=None, commit="unknown"):
    """What the board runs for `ariel hot --launcher`, the launcher's bytes on its stdin (sha: their
    SHA-256; commit: the build's `git describe`), or with sha None the image's launcher put back.
    The file is handled as hot_remote_script handles ariel-run's (set -e, staged in a .hot-new
    folder on the root file system and renamed into place, the image's copy kept once in
    HOT_L_ORIG through a .tmp folder, its own commit stamp), then the running launcher is ended so
    PID 1 starts the file in place (os/init/init.c: ./shell/ariel_launcher from /system/ariel, its
    pid in HOT_L_PID, started again 1 s after each end, given up until the next boot after 3 ends
    within 60 s):
    - refused before anything is written while a title runs (exit HOT_TITLE_RUNNING), or with no
      launcher running, or the test stand-in in its place (exit HOT_NO_LAUNCHER);
    - SIGTERM to the pid in HOT_L_PID; it must end within HOT_L_END_S s, a new pid (not the old
      one) must appear in HOT_L_PID within HOT_L_START_S s and still run HOT_L_STAY_S s later;
      any of these missing: exit HOT_NO_RESTART with the reason (PID 1's give-up line when its
      log has one). The file in place stays the new one: the caller says how to restore;
    - the board prints the SHA-256 of the file in place and of the running launcher's
      /proc/<pid>/exe; hot_launcher_verdict compares both with what was sent.
    No quote character: the string crosses the local argv and the board's shell."""
    if sha is not None and not re.match(r"^[0-9a-f]{64}$", sha):
        raise Fail(f"not a SHA-256: {sha}", EXIT_USAGE)
    if not re.match(r"^[0-9A-Za-z._-]{1,64}$", commit):
        raise Fail(f"not a commit name: {commit}", EXIT_USAGE)
    L, f, o, p = HOT_LAUNCHER, HOT_LAUNCHER_FILE, HOT_L_ORIG, HOT_L_PID
    n = posixpath.join(posixpath.dirname(L), ".hot-new")
    head = ["set -e",
            f"[ -f {L} ] || exit {HOT_NOT_ARIELOS}",
            f"if pidof {' '.join(HOT_L_TITLES)} >/dev/null; then echo ARIEL-HOT: a title is running; "
            f"exit {HOT_TITLE_RUNNING}; fi",
            f"if [ -f {HOT_L_TEST} ]; then echo ARIEL-HOT: the launcher test stand-in runs, not the launcher; "
            f"exit {HOT_NO_LAUNCHER}; fi",
            f"old=$(cat {p} 2>/dev/null) || old=",
            f"if [ x$old = x ] || ! kill -0 $old 2>/dev/null; then echo ARIEL-HOT: no launcher is running, "
            f"no live pid in {p}; exit {HOT_NO_LAUNCHER}; fi",
            f"if [ -f {HOT_L_STAMP} ]; then echo ARIEL-HOT: launcher swapped in before: $(cat {HOT_L_STAMP}); fi"]
    in_place = f"set -- $(sha256sum {L}); echo ARIEL-HOT: in place: {f} $1"
    restart = [
        "echo ARIEL-HOT: ending the launcher pid $old",
        "kill -TERM $old",
        f"i=0; while kill -0 $old 2>/dev/null; do i=$((i+1)); if [ $i -gt {HOT_L_END_S} ]; then "
        f"echo ARIEL-HOT: the launcher pid $old did not end {HOT_L_END_S} s after SIGTERM; exit {HOT_NO_RESTART}; fi; "
        "sleep 1; done",
        f"new=; i=0; while [ $i -lt {HOT_L_START_S} ]; do sleep 1; i=$((i+1)); new=$(cat {p} 2>/dev/null) || new=; "
        "if [ x$new != x ] && [ x$new != x$old ] && kill -0 $new 2>/dev/null; then break; fi; new=; done",
        f"if [ x$new = x ]; then echo ARIEL-HOT: no new launcher {HOT_L_START_S} s after pid $old ended; "
        f"grep launcher.FAIL.gave.up {HOT_L_INIT_LOG} 2>/dev/null | tail -n 1 || true; exit {HOT_NO_RESTART}; fi",
        f"sleep {HOT_L_STAY_S}",
        f"if ! kill -0 $new 2>/dev/null; then echo ARIEL-HOT: the new launcher pid $new ended within {HOT_L_STAY_S} s; "
        f"grep launcher.FAIL.gave.up {HOT_L_INIT_LOG} 2>/dev/null | tail -n 1 || true; exit {HOT_NO_RESTART}; fi",
        f"set -- $(sha256sum /proc/$new/exe); echo ARIEL-HOT: running: {f} pid $new $1",
        "echo ARIEL-HOT: restarted: pid $old ended, pid $new runs"]
    if sha is None:
        return "; ".join(head + [
            f"if [ ! -d {o} ]; then echo ARIEL-HOT: nothing to restore: the image launcher is in place; exit 0; fi",
            f"cp -p {o}/{f} {L}.hot",
            f"set -- $(sha256sum {o}/{f}); want=$1; set -- $(sha256sum {L}.hot); "
            f"[ $1 = $want ] || {{ echo ARIEL-HOT: {f} copied wrong; rm -f {L}.hot; exit 1; }}",
            f"mv {L}.hot {L}",
            in_place,
            f"rm -rf {o} {HOT_L_STAMP}",
            *restart,
            "echo ARIEL-HOT: restored: the image launcher"])
    return "; ".join(head + [
        "echo ARIEL-HOT: ready",
        f"rm -rf {n}; mkdir -p {n}",
        f"cat > {n}/{f} || {{ rm -rf {n}; exit {UPDATE_NO_ROOM}; }}",
        f"set -- $(sha256sum {n}/{f}); [ $1 = {sha} ] || {{ echo ARIEL-HOT: {f} arrived with SHA-256 $1, "
        f"not {sha}; rm -rf {n}; exit 1; }}",
        f"if [ ! -d {o} ]; then rm -rf {o}.tmp; mkdir -p {o}.tmp; cp -p {L} {o}.tmp/ "
        f"|| {{ rm -rf {o}.tmp {n}; exit {UPDATE_NO_ROOM}; }}; mv {o}.tmp {o}; fi",
        f"chmod 755 {n}/{f}",
        f"mv {n}/{f} {L}",
        f"rm -rf {n}",
        f"echo {commit} > {HOT_L_STAMP}",
        in_place,
        *restart,
        f"echo ARIEL-HOT: done: {commit}, until the next boot"])


# `ariel status`: which commit each part on the board comes from (the board only moves forward,
# docs/DECISIONS.md 2026-12-17, step A). The image's stamp is written by its build
# (os/br2-external/board/arielos/commit-stamp.sh); the two swap stamps by hot_remote_script and
# hot_launcher_script; ariel-lab's by deploy_stamp (`ariel test`'s upload).
IMAGE_STAMP = "/etc/arielos-commit"
LAB_STAMP = "ariel-lab/src/.ariel-commit"     # relative to the login's home
STATUS_STAMPS = (("image", IMAGE_STAMP, "Image", "none (no stamp: an image built before 2026-12-17, or not ArielOS)"),
                 ("hot", HOT_STAMP, "ariel hot", "none (the image's ariel-run)"),
                 ("hot_launcher", HOT_L_STAMP, "Launcher swap", "none (the image's launcher)"),
                 ("lab", LAB_STAMP, "ariel-lab", "none (nothing deployed)"))
COMMIT_RE = re.compile(r"^[0-9A-Za-z._-]{1,64}$")


def status_stamp_script():
    """The board's part of `ariel status` for the stamps: one stamp_<key>=<first line> line each,
    empty when the file is missing. No quote character: the string crosses the board's shell."""
    return "; ".join(f"echo stamp_{k}=$(head -n 1 {p} 2>/dev/null)" for k, p, _, _ in STATUS_STAMPS)


def status_stamps(kv):
    """[(label, value)] from the board's stamp_<key> lines: the commit (ariel-lab's whole line: the
    commit, when and from which PC), "none (...)" for a missing or empty stamp, and a value that is
    not a describe name said as such, never shown as a commit."""
    rows = []
    for key, path, label, none in STATUS_STAMPS:
        v = (kv.get(f"stamp_{key}") or "").strip()
        first = v.split(" ", 1)[0]
        if not v:
            rows.append((label, none))
        elif not COMMIT_RE.match(first if key == "lab" else v):
            rows.append((label, f"unreadable ({path} holds no commit name)"))
        else:
            rows.append((label, v))
    return rows


# `ariel log`: the launcher log over SSH (sdk/PROPOSAL-launcher-log.md 3A; os/README/board.md,
# "The launcher log"). ariel-logcat copies ariel-logd's socket to its stdout: the ring first (up
# to 64 MiB), then each line as it comes, "[log] N bytes lost (network)" where the ring overflowed.
LOGCAT = "/usr/bin/ariel-logcat"
LOGCAT_NO_SERVER = 1                    # ariel-logcat: no ariel-logd answers on the socket


# `ariel frame` (sdk/PROPOSAL-scripted-input.md step 2): the reply of ariel-run --send <sock> frame,
# "ok <path> <w> <h> <tiled|linear> <pitch> <pixel format> <bytes> <ms> copy_ms=<ms>"
FRAME_SOCK_RE = re.compile(r"/tmp/ariel-ctl-([0-9]+)/sock")
FRAME_RUNNER_DEFAULT = "ariel-lab/src/system/ariel-run"    # the deployed tree's (ariel test's cases)
NAV_KEEP = 5                            # `ariel frame` keeps the last 5 runs under private/frames/nav/
# A run folder `frame` / `frames` makes holds this file naming the worktree that made it. private/
# is one folder shared by every track's worktree (a junction to main's), so the rotation counts and
# deletes only the folders this worktree's `frame` made: a rotation from another worktree deleted
# title F's smoke36b-1000 and smoke36-2000 (found 2026-12-18). A folder without it (by hand, or before
# 2026-12-18) is never deleted.
NAV_OWNER = ".frame-owner"


def nav_mark(dest):
    """A new run folder: record that this worktree's `frame` made it (NAV_OWNER)."""
    with open(dest / NAV_OWNER, "w", encoding="utf-8", newline="\n") as f:
        f.write(str(ROOT) + "\n")


def nav_owned(d, owner):
    try:
        return (d / NAV_OWNER).read_text(encoding="utf-8").strip() == owner
    except OSError:
        return False


def nav_rotate(base, current, keep=NAV_KEEP, owner=None):
    """Before a new run's folder is made under base: delete the oldest run folders (by mtime) so
    that with current there are at most keep. Only real folders directly under base whose
    NAV_OWNER names owner (default: this worktree) are counted and deleted: a file, a link or a
    junction (private/ itself is one), another worktree's run, an unmarked folder are left alone."""
    if not base.is_dir():
        return []
    owner = str(ROOT) if owner is None else owner
    runs = sorted((d for d in base.iterdir() if d.name != current and d.is_dir() and
                   not d.is_symlink() and not d.is_junction() and nav_owned(d, owner)),
                  key=lambda d: (d.stat().st_mtime, d.name))
    gone = runs[:max(0, len(runs) - (keep - 1))]
    for d in gone:
        shutil.rmtree(d)
    return [d.name for d in gone]


def route_line(f, png, status, note):
    """One line of a run's route.txt: the frame, the status the run answered before it, the note
    (the command sent and why), so the route can be checked without the log."""
    st = status[3:] if status.startswith("ok ") else f"(status: {status or 'no answer'})"
    return (f"{png}  t={f['ms'] / 1000:.1f}s copy={f['copy_ms']}ms  {st}" +
            (f"  | {note}" if note else "")).replace(chr(10), " ").replace(chr(13), " ") + chr(10)


def parse_frame_reply(reply, sock):
    """The fields of a `frame` reply for the run behind sock, or Fail: the file must be frame-<n>.bin
    in that run's own directory (nothing else is fetched or deleted on the board)."""
    m = FRAME_SOCK_RE.fullmatch(sock or "")
    if not m:
        raise Fail(f"not a --pad-control socket: {sock} (/tmp/ariel-ctl-<pid>/sock)", EXIT_USAGE)
    t = (reply or "").split()
    if len(t) != 10 or t[0] != "ok" or not t[9].startswith("copy_ms="):
        raise Fail(f"the run answered: {reply or '(nothing)'}")
    pm = re.fullmatch(rf"/tmp/ariel-ctl-{m.group(1)}/(frame-[0-9]+)\.bin", t[1])
    if not pm or t[4] not in ("tiled", "linear") or not re.fullmatch(r"0x[0-9a-f]+", t[6]) or \
            not all(x.isdigit() for x in (t[2], t[3], t[5], t[7], t[8])):
        raise Fail(f"not a frame reply: {reply}")
    return {"path": t[1], "name": pm.group(1), "w": int(t[2]), "h": int(t[3]), "layout": t[4],
            "pitch": int(t[5]), "pf": t[6], "bytes": int(t[7]), "ms": int(t[8]), "copy_ms": t[9][8:]}


# `ariel frames`: the frames an ariel-run --pad-script run kept in its 0700 directory, each
# frame-<n>.bin with its frame-<n>.txt, one frames.txt line (libs/videoout.c frame_fields):
# "<file> <w> <h> <tiled|linear> <pitch in pixels> <pixel format> <bytes> <ms since start>"
FRAMES_DIR_RE = re.compile(r"/tmp/ariel-script-([0-9]+)/?")
FRAMES_FILE_RE = re.compile(r"(frame-[0-9]+)\.(bin|txt)")


def frames_listing(names):
    """The frame-<n> names with both their .bin and .txt in a --pad-script directory's listing, in
    frame order, and the other entries (an unpaired file, anything else)."""
    files, other = {}, []
    for n in (x.strip() for x in names):
        if not n:
            continue
        m = FRAMES_FILE_RE.fullmatch(n)
        if m:
            files.setdefault(m.group(1), set()).add(m.group(2))
        else:
            other.append(n)
    pairs = sorted((k for k, v in files.items() if v == {"bin", "txt"}), key=lambda k: int(k[6:]))
    other += sorted(f"{k}.{e}" for k, v in files.items() if v != {"bin", "txt"} for e in v)
    return pairs, other


def parse_frame_txt(line, name):
    """The fields of frame-<n>.txt (one frames.txt line) for the frame name, or Fail; the keys of
    parse_frame_reply's (no path, copy_ms '-': the line does not hold them)."""
    t = (line or "").split()
    if len(t) != 8 or t[0] != f"{name}.bin" or t[3] not in ("tiled", "linear") or \
            not re.fullmatch(r"0|0x[0-9a-f]+", t[5]) or not all(x.isdigit() for x in (t[1], t[2], t[4], t[6], t[7])):
        raise Fail(f"{name}.txt: not a frame line: {line!r}")
    return {"name": name, "w": int(t[1]), "h": int(t[2]), "layout": t[3], "pitch": int(t[4]), "pf": t[5],
            "bytes": int(t[6]), "ms": int(t[7]), "copy_ms": "-"}


def log_out_path(out=None, now=None):
    """Where `ariel log` writes: --out as given, else private/logs/board-YYYYMMDD-HHMMSS.log. Title
    names appear in the log, so without --out it never leaves private/ (never committed)."""
    if out:
        return Path(out)
    stamp = (now or datetime.now()).strftime("%Y%m%d-%H%M%S")
    return ROOT / "private" / "logs" / f"board-{stamp}.log"


LOG_REPLACED = b"[log] replaced by a new client"


def log_verdict(rc, stopped, tail):
    """(ok, what) of an `ariel log` session from ariel-logcat's exit (through ssh), Ctrl+C, and
    the file's last bytes. ariel-logd closes a client when a newer one connects and, when its
    socket has room, says so in a last line: that is a failure here, not an end."""
    if stopped:
        return True, "stopped by Ctrl+C"
    if rc == 0 and LOG_REPLACED in tail.rstrip().rsplit(b"\n", 1)[-1]:
        return False, "another client connected to the board's log and replaced this one"
    if rc == 0:
        return True, ("the stream ended: ariel-logd ended (it starts again in 1 s), or another client "
                      "replaced this one without room to say so")
    if rc == 255:
        return False, "no SSH session"
    if rc == LOGCAT_NO_SERVER:
        return False, ("ariel-logd does not answer on the board: an image older than the launcher log "
                       "(sdk/PROPOSAL-launcher-log.md), or ariel-logd given up (ARIEL-INIT: logd in "
                       "/run/ariel/init.log)")
    return False, f"ariel-logcat ended with exit {rc}"


def hot_verdict(rc, lines, shas=None, options=()):
    """(ok, what) of the board's answer: ok only with exit 0, the closing line, and, for a swap,
    each file in place hashing to what was sent (shas, in the order of HOT_FILES and then options), with
    no other option file."""
    if rc == HOT_TITLE_RUNNING:
        return False, "a title is running on the board: close it (Home) and run 'ariel hot' again; nothing was swapped"
    if rc == HOT_NOT_ARIELOS:
        return False, "the board has no /system/ariel/system/ariel-run: not ArielOS; nothing was swapped"
    if rc == 255:
        return False, "no SSH session (the board on ArielOS, the key in .env?); nothing was swapped"
    if rc:
        return False, f"the board's script stopped (exit {rc}); the lines above say where"
    if any(l.startswith("ARIEL-HOT: nothing to restore") for l in lines):
        return True, "nothing to restore: the image's files are in place"
    placed = {}
    for l in lines:
        m = re.match(r"^ARIEL-HOT: in place: (\S+) ([0-9a-f]{64})$", l)
        if m:
            placed[m.group(1)] = m.group(2)
    if shas is None:
        if set(placed) >= set(HOT_FILES):
            if HOT_RESTORED in lines:
                return True, "restored: the image's files"
            if HOT_RESTORED_PART in lines:
                return True, (f"restored: the image's {' and '.join(HOT_FILES)}. NOT the option files: the copy of the image's "
                              f"files was made by an older 'ariel hot', without {HOT_OPTIONS}/, so that folder was left as it "
                              "is; the board's next boot brings the image's back")
        return False, "the board did not confirm the restore"
    if not any(l.startswith("ARIEL-HOT: done:") for l in lines):
        return False, "the board did not say done"
    sent = dict(zip([*HOT_FILES, *options], shas))
    wrong = [f for f in sorted({*sent, *placed}) if placed.get(f) != sent.get(f)]
    if wrong:
        return False, f"the board says done, but {', '.join(wrong)} in place do(es) not hash to what was sent"
    return True, "swapped: the next title the launcher starts runs it (until the board's next boot)"


def hot_launcher_verdict(rc, lines, sha=None):
    """(ok, what) of the board's answer to hot_launcher_script: ok only with exit 0, the closing
    line, a restart reported, and the running launcher's binary hashing to the file in place,
    which for a swap is what was sent (sha)."""
    back = ("'ariel hot --launcher --restore' puts the image's launcher back; if no launcher runs "
            "(PID 1 gave up), a reboot brings the image's back")
    if rc == HOT_TITLE_RUNNING:
        return False, ("a title is running on the board: close it (Home) and run 'ariel hot --launcher' "
                       "again; nothing was swapped")
    if rc == HOT_NOT_ARIELOS:
        return False, f"the board has no {HOT_LAUNCHER}: not ArielOS; nothing was swapped"
    if rc == HOT_NO_LAUNCHER:
        return False, ("no launcher runs on the board (given up, the safe mode or the test stand-in): "
                       "nothing was swapped; a reboot starts it again")
    if rc == HOT_NO_RESTART:
        return False, f"the file is in place but the launcher did not restart as it should (the lines above); {back}"
    if rc == 255:
        return False, "no SSH session (the board on ArielOS, the key in .env?); nothing was swapped"
    if rc:
        return False, f"the board's script stopped (exit {rc}); the lines above say where"
    if any(l.startswith("ARIEL-HOT: nothing to restore") for l in lines):
        return True, "nothing to restore: the image's launcher is in place"
    placed = running = pid = None
    for l in lines:
        m = re.match(rf"^ARIEL-HOT: in place: {HOT_LAUNCHER_FILE} ([0-9a-f]{{64}})$", l)
        if m:
            placed = m.group(1)
        m = re.match(rf"^ARIEL-HOT: running: {HOT_LAUNCHER_FILE} pid ([0-9]+) ([0-9a-f]{{64}})$", l)
        if m:
            pid, running = m.group(1), m.group(2)
    closing = "ARIEL-HOT: restored: the image launcher" if sha is None else "ARIEL-HOT: done:"
    if not any(l.startswith(closing) for l in lines) or not placed or not running:
        return False, "the board did not confirm the swap and the restart"
    if sha is not None and placed != sha:
        return False, "the board says done, but the launcher in place does not hash to what was sent"
    if running != placed:
        return False, f"the launcher running (pid {pid}) is not the file in place; {back}"
    if sha is None:
        return True, f"restored: the image's launcher runs, pid {pid}"
    return True, f"swapped: the new launcher runs, pid {pid} (until the board's next boot)"


def hot_files(hot_dir=None, names=HOT_FILES):
    """[(name, bytes, sha256)] of the last `os/build.sh hot` (or hot-launcher, with its names),
    each checked against its SHA256SUMS: the names, then every option file the build listed. A listed
    file with any other name is refused, and so is a build of ariel-run with no option file (the swap
    would take the image's away)."""
    hot_dir = Path(hot_dir or HOT_DIR)
    sums = hot_dir / "SHA256SUMS"
    if not sums.is_file():
        raise Fail(f"no {sums}: nothing built yet (ariel hot builds it; os/build.sh hot, hot-launcher)", EXIT_USAGE)
    want = {}
    for line in sums.read_text(encoding="utf-8").splitlines():
        parts = line.split(None, 1)
        if len(parts) == 2:
            want[parts[1].lstrip("*")] = parts[0]
    options = sorted(set(want) - set(names))
    odd = [n for n in options if not HOT_NAME_RE.match(n)]
    if odd:
        raise Fail(f"{sums}: not the name of an option file ({HOT_OPTIONS}/<letters, digits, _ and ->.json): {', '.join(odd)}", EXIT_USAGE)
    if names == HOT_FILES and not options:
        raise Fail(f"{sums} lists no option file ({HOT_OPTIONS}/): built by an older os/build.sh? Build again "
                   "(ariel hot without --no-build)", EXIT_USAGE)
    out = []
    for name in [*names, *options]:
        f = hot_dir / name
        if not f.is_file() or name not in want:
            raise Fail(f"{f}: missing, or not in {sums}", EXIT_USAGE)
        data = f.read_bytes()
        sha = hashlib.sha256(data).hexdigest()
        if sha != want[name]:
            raise Fail(f"{f}: SHA-256 {sha}, not the {want[name]} its build wrote", EXIT_USAGE)
        out.append((name, data, sha))
    return out


def hot_tar(files):
    """A tar of the (name, bytes, sha) list, ariel-run 0755 and the rest 0644."""
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w") as t:
        for name, data, _ in files:
            info = tarfile.TarInfo(name)
            info.size, info.mode, info.mtime = len(data), 0o755 if name == "ariel-run" else 0o644, int(time.time())
            t.addfile(info, io.BytesIO(data))
    return buf.getvalue()


# ---------------------------------------------------------------- output

class Out:
    color = True
    CODES = {"cyan": "36", "gray": "90", "ok": "30;42", "bad": "97;41", "warn": "30;43",
             "info": "30;46", "red": "31", "yellow": "33", "bold": "1"}

    @classmethod
    def c(cls, text, style):
        return f"\033[{cls.CODES[style]}m{text}\033[0m" if cls.color else text

    @classmethod
    def step(cls, m):
        print(cls.c("[ariel] ", "cyan") + m, flush=True)

    @classmethod
    def ok(cls, m):
        print(cls.c("  OK  ", "ok") + " " + m, flush=True)

    @classmethod
    def bad(cls, m):
        print(cls.c(" FAIL ", "bad") + " " + m, flush=True)

    @classmethod
    def warn(cls, m):
        print(cls.c(" WARN ", "warn") + " " + m, flush=True)

    @classmethod
    def note(cls, m):
        print(cls.c(m, "gray"), flush=True)

    @classmethod
    def rule(cls):
        print(cls.c("-" * 64, "gray"), flush=True)


class Progress:
    """One status line on stderr: a bar for a known total (bytes), a spinner for work with none.
    live (a terminal): redrawn in place with '\\r', at most ~10 times a second. Not live (a pipe,
    --ci): no redraw; the bar prints one line at 25, 50, 75 and 100 %, and the spinner nothing.
    Lines printed through print_above() go to stdout above the status line."""

    BAR = 10
    SPIN = "|/-\\"

    def __init__(self, total=0, live=False, stream=None):
        self.total, self.live = total, live
        self.stream = stream or sys.stderr
        self.t0 = time.monotonic()
        self.last_draw = 0.0
        self.shown = ""            # the text on the status line now ("" when none)
        self.done = 0
        self.marks = set()         # the milestones already printed (not live)
        self.turn = 0
        self.lock = threading.Lock()

    @classmethod
    def bar_text(cls, done, total, elapsed):
        """[####......]  42%  12.8 / 30.5 MB  3.1 MB/s (MB: 10^6 bytes)."""
        pct = min(100, done * 100 // total) if total else 100
        fill = cls.BAR * pct // 100
        rate = done / elapsed if elapsed > 0 else 0.0
        return (f"[{'#' * fill}{'.' * (cls.BAR - fill)}] {pct:3d}%  "
                f"{done / 1e6:.1f} / {total / 1e6:.1f} MB  {rate / 1e6:.1f} MB/s")

    @classmethod
    def spin_text(cls, turn, elapsed, status, width):
        """| 03:07  >>> busybox 1.36.1 Building, cut to the terminal's width."""
        m, s = divmod(int(elapsed), 60)
        text = f"{cls.SPIN[turn % len(cls.SPIN)]} {m:02d}:{s:02d}  {status}".rstrip()
        return text[:max(width - 1, 10)]

    def _draw(self, text, end=""):
        pad = " " * max(0, len(self.shown) - len(text))
        self.stream.write("\r" + text + pad + end)
        self.stream.flush()
        self.shown = "" if end else text

    def _clear(self):
        if self.shown:
            self.stream.write("\r" + " " * len(self.shown) + "\r")
            self.stream.flush()
            self.shown = ""

    def advance(self, done, force=False):
        """The bar: done bytes of total."""
        with self.lock:
            self.done = done
            elapsed = time.monotonic() - self.t0
            if self.live:
                now = time.monotonic()
                if force or now - self.last_draw >= 0.1:
                    self.last_draw = now
                    self._draw(self.bar_text(done, self.total, elapsed))
                return
            pct = min(100, done * 100 // self.total) if self.total else 100
            for mark in (25, 50, 75, 100):
                if pct >= mark and mark not in self.marks:
                    self.marks.add(mark)
                    self.stream.write(self.bar_text(done, self.total, elapsed) + "\n")
                    self.stream.flush()

    def finish(self):
        """The bar at its last value; the line ends (live) or the 100 % line is printed once."""
        if self.live:
            with self.lock:
                self._draw(self.bar_text(self.done, self.total, time.monotonic() - self.t0), "\n")
        else:
            self.advance(self.done)

    def spin(self, status):
        """The spinner, elapsed time and a status (live only)."""
        if not self.live:
            return
        with self.lock:
            now = time.monotonic()
            if now - self.last_draw < 0.1:
                return
            self.last_draw = now
            self.turn += 1
            self._draw(self.spin_text(self.turn, now - self.t0, status,
                                      shutil.get_terminal_size().columns))

    def stop(self):
        """Take the status line away."""
        with self.lock:
            self._clear()

    def print_above(self, line):
        """A line on stdout, above the status line, which is drawn again."""
        with self.lock:
            text = self.shown
            self._clear()
            print(line, flush=True)
            if text:
                self._draw(text)

    def elapsed(self):
        m, s = divmod(int(time.monotonic() - self.t0), 60)
        return f"{m:02d}:{s:02d}"


def run_build(argv, log, live):
    """Run the image build (argv) with its output merged into log, overwritten. live: one status
    line (a spinner, the time, the last '>>> ' line: Buildroot's package steps; the build has no
    known total, so no percentage), and the log's last 30 lines on a failure. Not live: the lines
    pass through to stdout as they come. Returns the exit code."""
    log = Path(log)
    log.parent.mkdir(parents=True, exist_ok=True)
    prog = Progress(live=live)
    last = ["starting"]
    p = subprocess.Popen(argv, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)

    def reader():
        with open(log, "w", encoding="utf-8", newline="\n") as f:
            for raw in iter(p.stdout.readline, b""):
                line = raw.decode("utf-8", errors="replace").rstrip("\r\n")
                f.write(line + "\n")
                f.flush()
                if line.startswith(">>> "):
                    last[0] = line
                if not live:
                    print(line, flush=True)

    t = threading.Thread(target=reader, daemon=True)
    t.start()
    try:
        while t.is_alive():
            prog.spin(last[0])
            t.join(0.1)
        rc = p.wait()
    finally:
        prog.stop()
    if rc and live:
        tail = log.read_text(encoding="utf-8", errors="replace").splitlines()[-30:]
        Out.rule()
        for line in tail:
            print(line)
        Out.rule()
    elif not rc:
        Out.step(f"built in {prog.elapsed()}; the build's output: {log}")
    return rc


def setup_output(no_color):
    for s in (sys.stdout, sys.stderr):
        try:
            s.reconfigure(encoding="utf-8", errors="replace")
        except (AttributeError, ValueError):
            pass
    Out.color = not no_color and sys.stdout.isatty() and not env("NO_COLOR")
    if Out.color and os.name == "nt":
        os.system("")   # turns on the console's ANSI handling (Windows 10+)


# ---------------------------------------------------------------- plans

def plan_path(name):
    return PLANS / f"{name}.tests"


def plan_names():
    return sorted(p.stem for p in PLANS.glob("*.tests"))


def parse_plan(text):
    """The plan's cases: [(name, mode, timeout, command, question)], and its #! directives."""
    cases, directives = [], []
    for line in text.splitlines():
        s = line.strip()
        if s.startswith("#!"):
            directives.append(s[2:].strip())
            continue
        if not s or s.startswith("#"):
            continue
        f = [x.strip() for x in s.split("|")]
        while len(f) < 5:
            f.append("")
        cases.append((f[0], f[1], f[2], f[3], f[4]))
    return cases, directives


def plan_needs_you(text):
    """A reason when a plan needs the author (the screen, sudo, a locked clock, or a plan's own
    "#!attended <why>": no sudo and no screen, yet someone must be at the board), else None."""
    cases, directives = parse_plan(text)
    for d in directives:
        if d.split(None, 1)[0:1] == ["attended"]:
            return "needs the author at the board: " + (d.split(None, 1)[1:] or ["(no reason given)"])[0]
    if any(d.startswith("clock") for d in directives):
        return "locks the GPU clock (sudo)"
    if any(c[1] == "kms" for c in cases):
        return "uses the screen (stops the graphical session, sudo)"
    if any(re.search(r"(^|[\s;&(|])sudo(\s|$)", c[3]) for c in cases):
        return "asks for sudo"
    return None


def plan_summary(text):
    """The plan's first comment line, for the listing."""
    for line in text.splitlines():
        s = line.strip()
        if s.startswith("#") and not s.startswith("#!"):
            s = s.lstrip("#").strip()
            if s and not s.lower().startswith("format:"):
                return s
    return ""


def plan_area_dir(plan):
    area = plan.split("-", 1)[0]
    return PLAN_DIRS.get(area, area)


# ---------------------------------------------------------------- ArielOS (the image) runs

def parse_board_system(out):
    """'arielos' or 'bazzite' from SYSTEM_PROBE's output. ArielOS is os-release ID=buildroot with
    /etc/arielos-login; a Buildroot without that file is no system this tool knows."""
    kv = dict(l.split("=", 1) for l in out.splitlines() if "=" in l)
    if kv.get("id") == "buildroot":
        if kv.get("arielos") == "1":
            return "arielos"
        raise Fail("the board runs a Buildroot system without /etc/arielos-login: not ArielOS, "
                   "not Bazzite; no runner for it", EXIT_USAGE)
    return "bazzite"


def selected_cases(text, cases):
    return [c for c in parse_plan(text)[0] if not cases or c[0] in cases]


def os_refusal(plan, text, cases):
    """Why the plan (only the cases given, or every case) cannot run on ArielOS yet, else None.
    The same refusals as the board-side runner (tools/remote/ariel-run-os.sh)."""
    if any(d.startswith("clock") for d in parse_plan(text)[1]):
        return f"plan {plan} locks the GPU clock (#!clock, sudo): not supported on ArielOS yet"
    for name, mode, _, cmd, _ in selected_cases(text, cases):
        if mode == "kms":
            return f"case {name} of plan {plan} uses the screen (mode kms): not supported on ArielOS yet"
        if re.search(r"(^|[\s;&(|])sudo(\s|$)", cmd):
            return (f"case {name} of plan {plan} runs a command under sudo: not supported on ArielOS "
                    "(no sudo; the user is root)")
        if re.search(r"(^|[\s;&(|])(bash|python3?)(\s|$)", cmd):
            return f"case {name} of plan {plan} runs bash or python3: ArielOS has neither"
    return None


def os_build_targets(plan, text, cases):
    """(area, [make targets]) for the cases: every ./<path> a command runs is a program of the
    plan's area, built there by its Makefile; anything else is refused by name."""
    area = plan_area_dir(plan)
    targets = []
    for name, _, _, cmd, _ in selected_cases(text, cases):
        for p in re.findall(r"(?:^|[\s;&|(])\./([^\s;&|()'\"]+)", cmd):
            if not p.startswith(area + "/"):
                raise Fail(f"case {name} of plan {plan} runs ./{p}, not a program of the area "
                           f"{area}: not built for ArielOS yet", EXIT_USAGE)
            if p[len(area) + 1:] not in targets:
                targets.append(p[len(area) + 1:])
    if not targets:
        raise Fail(f"the cases of plan {plan} run no program of {area}: nothing to build for "
                   "ArielOS", EXIT_USAGE)
    return area, targets


# The top-level folders whose files a case may name as data (blobs, pair files, scripts run by sh).
OS_DATA_ROOTS = ("tests/", "os/", "tools/", "samples/", "shell/", "system/")


def os_data_files(plan, text, cases):
    """The repository files the cases name as arguments (not ./programs: those are built): every
    word that starts with one of OS_DATA_ROOTS, without a shell variable or '..', shipped from this
    tree as it is. A word that names no file here is refused by name (a blob not built yet)."""
    files = []
    for name, _, _, cmd, _ in selected_cases(text, cases):
        for w in re.findall(r"(?:^|[\s;&|(=])([A-Za-z0-9_][^\s;&|()'\"]*)", cmd):
            if not w.startswith(OS_DATA_ROOTS) or "$" in w or ".." in w.split("/"):
                continue
            if not (ROOT / w).is_file():
                raise Fail(f"case {name} of plan {plan} names {w}, which is not a file in this tree "
                           "(not built yet? `ariel build` first)", EXIT_USAGE)
            if w not in files:
                files.append(w)
    return files


def os_outside_files(area):
    """The files outside the ArielOS build's copied folders (the area's top folder and sdk/) that
    the area's Makefile names as a "../../<path>" that exists in the tree (tests/graphics' tex_test
    includes tools/texc/tex_pattern.h; tests/agc's scanout builds system/libs/fps_overlay.c): copied
    one by one, so a program that needs one builds. Paths into sdk/ or the top folder are skipped
    (already copied); a name that is not a file in the tree (a tool run on the host) is skipped.
    Only the Makefile is read, not #include chains: a header that only another file includes is not
    found (none today: tex_pattern.h includes <stdint.h> only, fps_overlay.h no project header); the
    build then fails loudly on it."""
    top = area.split("/", 1)[0]
    mk = ROOT / area / "Makefile"
    if not mk.is_file():
        return []
    depth = "../" * len(Path(area).parts)
    out = []
    for m in re.finditer(re.escape(depth) + r"([A-Za-z0-9_./-]+)", mk.read_text(encoding="utf-8")):
        f = m.group(1).rstrip("/")
        if ".." in f.split("/") or f.split("/", 1)[0] in ("sdk", top):
            continue
        if (ROOT / f).is_file() and f not in out:
            out.append(f)
    return out


def os_build_script(area, targets):
    """The build in OS_BUILDER_IMAGE: the SDK and the area's top-level folder (tests/ for
    tests/perf: a sibling's header) copied from the read-only tree into the
    container's own /tmp (sdk/build and the area's ariel-dev binaries in the tree are never
    written), every target remade (-B) with the image's cross gcc and pkg-config (Buildroot's
    wrapper, the image's sysroot), each checked to be x86-64 ELF needing no newer glibc symbol
    version than the image's libc.so.6 defines. The targets come out on stdout as a tar."""
    b = "/tmp/ariel-os-build"
    tools = f"{OS_OUT}/host/bin"
    libc = f"{OS_OUT}/host/{OS_TRIPLE}/sysroot/lib/libc.so.6"
    files = " ".join(f"{area}/{t}" for t in targets)
    # The area's whole top-level folder (tests/, not only tests/perf/): a program may include a
    # sibling's header (tests/perf/overdraw_scene.h includes ../graphics/blend_ref.h).
    top = area.split("/", 1)[0]
    return "\n".join([
        "set -e",
        f"rm -rf {b}; mkdir -p {b}/{top}",
        f"cp -a /src/sdk {b}/sdk; rm -rf {b}/sdk/build",
        f"cp -a /src/{top}/. {b}/{top}/",
        # system's libs/sys_blobs.c, remade by -B, is made from these two shader blobs (built by
        # ariel-dev, not versioned): without them a system program that links it cannot build
        f"mkdir -p {b}/tests/graphics; for f in tri_vs.asb tri_fs.asb; do "
        f"[ ! -f /src/tests/graphics/$f ] || cp -a /src/tests/graphics/$f {b}/tests/graphics/; done",
        # the files outside the copied folders the area's Makefile names (os_outside_files)
        *[f"mkdir -p {b}/{posixpath.dirname(f) or '.'}; cp -a /src/{f} {b}/{f}" for f in os_outside_files(area)],
        f"export PATH={tools}:$PATH",
        f"make -B -C {b}/{area} CC={OS_TRIPLE}-gcc AR={OS_TRIPLE}-ar {' '.join(targets)} >&2",
        f"have=$({OS_TRIPLE}-readelf -V {libc} | grep -o 'GLIBC_2[.0-9]*' | sort -uV | tail -n 1)",
        f"for f in {files}; do",
        f"  {OS_TRIPLE}-readelf -h {b}/$f | grep -q 'Machine:.*X86-64' || "
        "{ echo \"[ariel] $f: not an x86-64 ELF\" >&2; exit 1; }",
        f"  need=$({OS_TRIPLE}-readelf -V {b}/$f | grep -o 'GLIBC_2[.0-9]*' | sort -uV | tail -n 1)",
        "  top=$(printf '%s\\n%s\\n' \"$need\" \"$have\" | sort -V | tail -n 1)",
        "  [ \"$top\" = \"$have\" ] || { echo \"[ariel] $f needs $need, the image's glibc has $have\" >&2; exit 1; }",
        "  echo \"[ariel] $f: x86-64 ELF, needs up to $need; the image's glibc defines up to $have\" >&2",
        "done",
        f"tar -cf - -C {b} {files}",
    ])


def os_upload_tgz(build_tar, plan, stamp, dest, data_files=()):
    """The run's tree on the board, only what the plan needs: the built programs (from the build's
    tar, modes kept), the data files the cases name (os_data_files, mode 644), the plan, the ArielOS
    runner and the deployed commit stamp."""
    with tarfile.open(dest, "w:gz") as out:
        with tarfile.open(fileobj=io.BytesIO(build_tar), mode="r:") as src:
            for m in src.getmembers():
                if m.isfile():
                    data = src.extractfile(m).read()
                    name = m.name[2:] if m.name.startswith("./") else m.name
                    info = tarfile.TarInfo(f"./{name}")
                    info.size, info.mode, info.mtime = len(data), m.mode, m.mtime
                    out.addfile(info, io.BytesIO(data))
        for rel, mode in ((f"tests/plans/{plan}.tests", 0o644), (OS_RUNNER, 0o755),
                          *((d, 0o644) for d in data_files)):
            data = (ROOT / rel).read_bytes()
            info = tarfile.TarInfo(f"./{rel}")
            info.size, info.mode, info.mtime = len(data), mode, int(time.time())
            out.addfile(info, io.BytesIO(data))
        data = stamp.encode()
        info = tarfile.TarInfo("./.ariel-commit")
        info.size, info.mtime = len(data), int(time.time())
        out.addfile(info, io.BytesIO(data))


def needs_pc_report(run):
    """A run the ArielOS runner made (meta.env system=arielos) has no report until the PC makes it."""
    meta = Path(run) / "meta.env"
    return (not (Path(run) / "summary.json").is_file() and meta.is_file()
            and "system=arielos" in meta.read_text(encoding="utf-8", errors="replace").splitlines())


# ---------------------------------------------------------------- JUnit from summary.json

def junit_xml(summary):
    """The run as JUnit XML (one testsuite). UNVERIFIED and SKIP are <skipped/>: not judged."""
    tests = summary.get("tests", [])
    fails = [t for t in tests if t.get("status") not in ("PASS", "INFO", "SKIP", "UNVERIFIED")]
    skips = [t for t in tests if t.get("status") in ("SKIP", "UNVERIFIED")]

    def secs(v):
        try:
            return f"{float(v):.2f}"
        except (TypeError, ValueError):
            return "0"

    suite = ET.Element("testsuite", {
        "name": str(summary.get("phase") or ""), "tests": str(len(tests)),
        "failures": str(len(fails)), "skipped": str(len(skips)), "errors": "0",
        "time": secs(summary.get("duration_s")),
    })
    ET.SubElement(ET.SubElement(suite, "properties"), "property",
                  {"name": "run_id", "value": str(summary.get("run_id") or "")})
    for t in tests:
        tc = ET.SubElement(suite, "testcase", {
            "classname": str(summary.get("phase") or ""), "name": str(t.get("name")),
            "time": secs(t.get("duration_s"))})
        st = t.get("status")
        detail = f"exit {t.get('exit')}" + (f": {t['meaning']}" if t.get("meaning") else "")
        if st == "UNVERIFIED":
            ET.SubElement(tc, "skipped", {"message": "the visual question was not judged"})
        elif st == "SKIP":
            ET.SubElement(tc, "skipped", {"message": "skipped after an earlier failure"})
        elif t in fails:
            ET.SubElement(tc, "failure", {"message": f"{st} ({detail})"})
    return ET.tostring(suite, encoding="unicode")


def overall_exit(overall):
    return EXIT_OK if overall in ("PASS", "PARTIAL", "INFO") else EXIT_FAIL


# ---------------------------------------------------------------- the program

class Ariel:
    def __init__(self, args):
        self.a = args
        self.env_from = load_first_env(worktree_roots())
        self.target, self.source, self.ssh_opts = resolve_target(getattr(args, "board", None))
        self.ci = bool(getattr(args, "ci", False) or env("CI"))
        self._fedora = None
        self._system = None

    def system(self):
        """The board's system, read once: 'arielos' or 'bazzite' (parse_board_system)."""
        if not self._system:
            rc, out = self.remote_out(SYSTEM_PROBE)
            if rc:
                raise Fail(f"could not read the board's system (exit {rc}): {out}", EXIT_OFFLINE)
            self._system = parse_board_system(out)
        return self._system

    # ---- processes
    def remote_out(self, cmd):
        r = subprocess.run(["ssh", *self.ssh_opts, "-o", "BatchMode=yes", self.target, cmd],
                           stdin=subprocess.DEVNULL, capture_output=True, text=True,
                           encoding="utf-8", errors="replace")
        return r.returncode, r.stdout.strip()

    def remote_tty(self, cmd):
        tty = "-t" if sys.stdin.isatty() else "-T"
        return subprocess.call(["ssh", *self.ssh_opts, tty, self.target, cmd])

    def scp(self, src, dst):
        return subprocess.call(["scp", *self.ssh_opts, "-q", src, dst])

    def online(self):
        rc, out = self.remote_out("echo ok")
        return rc == 0 and out == "ok"

    def require_online(self):
        if not self.online():
            raise Fail(f"no SSH to '{self.target}' (target from {self.source}). Check: the board is "
                       f"on, the cable, ARIEL_BC_* in .env, a manual 'ssh {self.target}', the key "
                       f"in ~/.ssh/authorized_keys.", EXIT_OFFLINE)

    # ---- containers
    @staticmethod
    def engine():
        order = ["podman", "docker"] if sys.platform.startswith("linux") else ["docker", "podman"]
        for e in order:
            if shutil.which(e):
                return e
        raise Fail("no container engine: install Docker Desktop (Windows, macOS) or podman / "
                   "docker (Linux)", EXIT_USAGE)

    @staticmethod
    def platform_args():
        # the images are Fedora x86_64: an arm64 host (Apple Silicon) runs them emulated
        return ["--platform", "linux/amd64"] if platform.machine().lower() in ("arm64", "aarch64") else []

    def fedora(self, ask_board=True):
        if self._fedora:
            return self._fedora
        f = env("ARIEL_FEDORA")
        if not f and ask_board and not self.ci:
            rc, out = self.remote_out("rpm -E %fedora")
            if rc == 0 and out.isdigit():
                f = out
            else:
                Out.warn("could not read the board's Fedora version; using 44")
        self._fedora = f or "44"
        return self._fedora

    def image_exists(self, image):
        return subprocess.run([self.engine(), "image", "inspect", image], stdout=subprocess.DEVNULL,
                              stderr=subprocess.DEVNULL).returncode == 0

    def volume_exists(self, volume):
        return subprocess.run([self.engine(), "volume", "inspect", volume], stdout=subprocess.DEVNULL,
                              stderr=subprocess.DEVNULL).returncode == 0

    def ensure_dev_image(self, fed, rebuild=False):
        image = f"ariel-dev:f{fed}"
        if rebuild or not self.image_exists(image):
            Out.step(f"building the image {image} (a few minutes, once)")
            rc = subprocess.call([self.engine(), "build", *self.platform_args(), "-t", image,
                                  "--build-arg", f"FEDORA_VERSION={fed}", str(ROOT / "docker")])
            if rc:
                raise Fail(f"could not build {image}")
        return image

    def ensure_mesa_image(self):
        image = env("ARIEL_MESA_IMAGE") or MESA_IMAGE_DEFAULT
        if not self.image_exists(image):
            self.ensure_dev_image("44")
            Out.step(f"building the image {image} (~6 minutes, once; docker/mesa/README.md)")
            rc = subprocess.call([self.engine(), "build", *self.platform_args(), "-t", image,
                                  str(ROOT / "docker" / "mesa")])
            if rc:
                raise Fail(f"could not build {image}")
        return image

    def container(self, image, cmd, workdir="/work", interactive=False, mounts=()):
        z = ":Z" if sys.platform.startswith("linux") else ""
        mount = f"{ROOT}:/work" + z
        args = [self.engine(), "run", "--rm", *self.platform_args(), "-v", mount, "-w", workdir]
        for host, inside in mounts:
            args += ["-v", f"{host}:{inside}{z}"]
        if interactive:
            args.append("-it")
        return subprocess.call(args + [image] + cmd)

    # ---- build and upload
    def build_dirs(self, dirs, ask_board=True):
        dirs = [d for d in dirs if (ROOT / d / "Makefile").is_file()]
        if not dirs:
            Out.warn("nothing to build (no Makefile)")
            return
        fed = self.fedora(ask_board)
        image = self.ensure_dev_image(fed)
        Out.step(f"building {', '.join(dirs)} in {image}")
        script = "set -e; " + "; ".join(f"make -C {d}" for d in dirs)
        if self.container(image, ["bash", "-c", script]):
            raise Fail("build failed")
        Out.ok(f"built {', '.join(dirs)}")

    @staticmethod
    def deploy_stamp():
        """(commit, the .ariel-commit line): what was deployed, when, from which PC."""
        try:
            commit = subprocess.run(["git", "-C", str(ROOT), "describe", "--always", "--dirty"],
                                    capture_output=True, text=True).stdout.strip() or "no-git"
        except OSError:
            commit = "no-git"
        return commit, f"{commit} @ {datetime.now().isoformat(timespec='seconds')} from {platform.node()}\n"

    def upload(self):
        self.require_online()
        commit, stamp = self.deploy_stamp()
        skip = {".git", "private", "captures", "PROJECT.md", ".env"}
        Out.step(f"packaging ({commit})")
        fd, tgz = tempfile.mkstemp(prefix="ariel-upload-", suffix=".tgz")
        os.close(fd)
        try:
            with tarfile.open(tgz, "w:gz") as tar:
                for entry in sorted(ROOT.iterdir()):
                    if entry.name not in skip:
                        tar.add(str(entry), arcname=f"./{entry.name}")
                info = tarfile.TarInfo("./.ariel-commit")
                data = stamp.encode()
                info.size, info.mtime = len(data), int(time.time())
                tar.addfile(info, io.BytesIO(data))
            Out.step(f"uploading {os.path.getsize(tgz) // 1024} KB to {self.target}")
            if self.scp(tgz, f"{self.target}:ariel-lab-upload.tgz"):
                raise Fail("scp failed")
        finally:
            os.unlink(tgz)
        rc, out = self.remote_out(
            "set -e; mkdir -p ariel-lab/runs; rm -rf ariel-lab/src.new; mkdir ariel-lab/src.new; "
            "tar -xzf ariel-lab-upload.tgz -C ariel-lab/src.new; "
            "bash ariel-lab/src.new/tools/remote/ariel-install.sh ariel-lab/src.new; "
            "rm -rf ariel-lab/src; mv ariel-lab/src.new ariel-lab/src; rm -f ariel-lab-upload.tgz; "
            "cat ariel-lab/src/.ariel-commit")
        if rc:
            raise Fail(f"extraction on the board failed:\n{out}")
        Out.ok(f"on the board in ~/ariel-lab/src: {out}")

    # ---- reports
    @staticmethod
    def extract(tgz, dest):
        with tarfile.open(tgz, "r:gz") as tar:
            if hasattr(tarfile, "data_filter"):
                tar.extractall(dest, filter="data")
            else:
                tar.extractall(dest)

    def download(self, remote_dir, name, dest):
        """tar <remote_dir>/<name> on the board, bring it into dest."""
        rc, _ = self.remote_out(f"tar -czf ariel-lab/dl.tgz -C {remote_dir} {name}")
        if rc:   # ArielOS: busybox tar has no -z
            self.remote_out(f"tar -cf - -C {remote_dir} {name} | gzip > ariel-lab/dl.tgz")
        fd, local = tempfile.mkstemp(prefix="ariel-dl-", suffix=".tgz")
        os.close(fd)
        try:
            for attempt in range(1, 4):
                rc = self.scp(f"{self.target}:ariel-lab/dl.tgz", local)
                if rc == 0:
                    break
                Out.warn(f"download attempt {attempt} failed (exit {rc})")
                time.sleep(2)
            else:
                raise Fail("download failed; retry with: ariel report")
            self.remote_out("rm -f ariel-lab/dl.tgz")
            dest.mkdir(parents=True, exist_ok=True)
            self.extract(local, dest)
        finally:
            os.unlink(local)

    def fetch(self, run_id=None):
        self.require_online()
        if not run_id:
            rc, run_id = self.remote_out("cat ariel-lab/runs/LATEST")
            if rc or not run_id:
                raise Fail("no runs on the board")
        if not re.match(r"^[A-Za-z0-9._-]+$", run_id):
            raise Fail(f"not a run id: {run_id}", EXIT_USAGE)
        Out.step(f"downloading run {run_id}")
        self.download("ariel-lab/runs", run_id, CAPTURES)
        if needs_pc_report(CAPTURES / run_id):
            Out.step("making report.md and summary.json here (ArielOS has no python3)")
            if subprocess.call([sys.executable, "-I", "-B", str(ROOT / "tools" / "remote" / "ariel-report.py"),
                                str(CAPTURES / run_id)], stdout=subprocess.DEVNULL):
                Out.warn("ariel-report.py failed (the raw logs are in the run folder)")
        code = self.show(CAPTURES / run_id)
        self.fetch_frames(run_id)
        return code

    def show(self, run):
        """The colour summary, junit.xml, the clipboard; the exit code of the run."""
        sfile, report = run / "summary.json", run / "report.md"
        if not sfile.is_file():
            subprocess.call([sys.executable, str(ROOT / "tools" / "remote" / "ariel-report.py"),
                             str(run)], stdout=subprocess.DEVNULL)
        if not sfile.is_file():
            raise Fail(f"no summary.json in {run}")
        s = json.loads(sfile.read_text(encoding="utf-8"))
        (run / "junit.xml").write_text(junit_xml(s), encoding="utf-8")
        Out.rule()
        print(f"  Run {s.get('run_id')}   plan {s.get('phase')}   {s.get('duration_s')} s")
        Out.rule()
        for t in s.get("tests", []):
            label = f"{t['name']:<16} exit {str(t.get('exit')):<4} {str(t.get('duration_s')):>6} s  {t.get('meaning', '')}"
            st = t.get("status")
            if st == "PASS":
                Out.ok(label)
            elif st in ("SKIP", "UNVERIFIED"):
                Out.warn(f"{st} {label}")
            elif st == "INFO":
                Out.step(label)
            else:
                Out.bad(f"{st} {label}" if st != "FAIL" else label)
        if s.get("diagnostics"):
            Out.rule()
            print(Out.c("  Automatic diagnosis:", "cyan"))
            for d in s["diagnostics"]:
                style = {"ERROR": "red", "WARN": "yellow"}.get(d["severity"], "gray")
                print(Out.c(f"   [{d['severity']}] {d['test']}: {d['message']}", style))
        Out.rule()
        overall = s.get("overall")
        banner = {"PASS": ("  RESULT: PASS ", "ok"), "PARTIAL": ("  RESULT: PARTIAL ", "warn"),
                  "INFO": ("  COLLECTION DONE (logs) ", "info")}.get(overall, ("  RESULT: FAIL ", "bad"))
        print(Out.c(*banner))
        print(f"  Report: {report}")
        if overall == "PARTIAL":
            Out.note("  (PARTIAL: some cases were not judged or were skipped; see the report)")
        if not getattr(self.a, "no_clipboard", False) and not self.ci and report.is_file():
            if copy_to_clipboard(report.read_text(encoding="utf-8")):
                Out.note("  (report.md copied to the clipboard: paste it into the conversation)")
        return overall_exit(overall)

    def fetch_frames(self, run_id):
        """Every ARIEL_FRAME_DUMP case dir this run wrote comes to private/frames/<run>/<case>/ (a
        title's content: never captures/, never committed); frames_png.sh turns each frame into a
        PNG in ariel-mesa. Only the paths are printed."""
        rc, out = self.remote_out(
            f"start=$(sed -n 's/^start=//p' ariel-lab/runs/{run_id}/meta.env); [ -z \"$start\" ] && exit 0; "
            "cd ariel-lab/private/frames 2>/dev/null || exit 0; "
            "find . -mindepth 2 -maxdepth 2 -name frames.txt -newermt \"$start\" -printf '%h\\n' | "
            "sed 's|^\\./||' | sort")
        cases = [c for c in out.splitlines() if re.match(r"^[A-Za-z0-9._-]+$", c)]
        if not cases:
            return
        dest = ROOT / "private" / "frames" / run_id
        image = self.ensure_mesa_image()
        Out.rule()
        for c in cases:
            Out.step(f"downloading the frames of {c}")
            try:
                self.download("ariel-lab/private/frames", c, dest)
            except Fail as e:
                Out.warn(f"frames of {c}: {e}")
                continue
            if self.container(image, ["sh", "frames_png.sh", f"/work/private/frames/{run_id}/{c}"],
                              workdir="/work/tools/texc"):
                Out.warn(f"frames of {c}: frames_png.sh failed in {image}")
                continue
            for png in sorted((dest / c).glob("*.png")):
                print(f"  {png}")
            blocks = dest / c / "blocks.txt"
            if blocks.is_file():
                for line in blocks.read_text(encoding="utf-8").splitlines():
                    print(f"  {line}")

    # ---- commands
    def cmd_status(self):
        if getattr(self.a, "wait", False):
            Out.step(f"waiting for {self.target} to answer (up to 5 min)...")
            deadline = time.time() + 300
            while time.time() < deadline:
                if self.online():
                    print()
                    Out.ok(f"{self.target} is back")
                    return EXIT_OK
                print(".", end="", flush=True)
                time.sleep(5)
            print()
            raise Fail(f"{self.target} did not answer within 5 min", EXIT_OFFLINE)
        state = (".env loaded" if self.env_from == ROOT else f".env of {self.env_from}" if self.env_from
                 else "no .env (copy .env.example to .env)")
        Out.step(f"board: {self.target}  (from {self.source}; {state})")
        t0 = time.time()
        self.require_online()
        Out.ok(f"SSH '{self.target}' answers ({(time.time() - t0) * 1000:.0f} ms per command)")
        _, info = self.remote_out(
            "echo fedora=$(rpm -E %fedora); echo kernel=$(uname -r); "
            "echo os=$(. /etc/os-release; echo $PRETTY_NAME); echo podman=$(command -v podman); "
            "echo python=$(command -v python3); echo session=$(systemctl is-active graphical.target); "
            "echo sudo_nopass=$(sudo -n true 2>/dev/null && echo yes || echo no); "
            f"{status_stamp_script()}; "
            "echo amdgpu=$(ls /dev/dri 2>/dev/null | tr '\\n' ' ')")
        kv = dict(l.split("=", 1) for l in info.splitlines() if "=" in l)
        Out.rule()
        for label, key in (("OS", "os"), ("Fedora", "fedora"), ("Kernel", "kernel"),
                           ("/dev/dri", "amdgpu"), ("Session", "session")):
            print(f"{label:<14} {kv.get(key, '')}")
        Out.rule()
        print("Commits on the board:")
        for label, value in status_stamps(kv):
            print(f"  {label:<14} {value}")
        Out.rule()
        (Out.ok if kv.get("python") else Out.warn)(
            "python3 present (the report is made on the board)" if kv.get("python")
            else "python3 missing on the board: the report will be made here")
        (Out.ok if kv.get("sudo_nopass") == "yes" else Out.warn)(
            "passwordless sudo" if kv.get("sudo_nopass") == "yes"
            else "sudo asks for the password once per run that needs it")
        fed = kv.get("fedora", "44")
        try:
            if self.image_exists(f"ariel-dev:f{fed}"):
                Out.ok(f"local image ariel-dev:f{fed} (the board's Fedora version)")
            else:
                Out.warn(f"no image ariel-dev:f{fed} yet; the first build makes it (a few minutes)")
        except Fail as e:
            Out.warn(str(e))
        return EXIT_OK

    def cmd_build(self):
        what = getattr(self.a, "area", None)
        if not what:
            self.build_dirs(BUILD_ALL)
            return EXIT_OK
        d = PLAN_DIRS.get(what) or (plan_area_dir(what) if plan_path(what).is_file() else what)
        if not (ROOT / d).is_dir():
            raise Fail(f"no area or folder '{what}' (areas: {', '.join(PLAN_DIRS)}, system)", EXIT_USAGE)
        self.build_dirs([d])
        return EXIT_OK

    def cmd_check(self):
        failed = []

        def step(label, rc):
            (Out.ok if rc == 0 else Out.bad)(label)
            if rc:
                failed.append(label)

        Out.step("every CPU check (no board)")
        rc = subprocess.call([sys.executable, "-I", str(ROOT / "tools" / "plan_lint.py"),
                              *[str(p) for p in sorted(PLANS.glob("*.tests"))]])
        step("plan_lint", rc)
        step("plan_lint --self-test", subprocess.call(
            [sys.executable, "-I", str(ROOT / "tools" / "plan_lint.py"), "--self-test"]))
        step("ariel_test", subprocess.call([sys.executable, "-I", str(ROOT / "tools" / "ariel_test.py")]))
        step("claims_test", subprocess.call([sys.executable, "-I", str(ROOT / "tools" / "claims_test.py")]))
        step("claims_test --control", subprocess.call(
            [sys.executable, "-I", str(ROOT / "tools" / "claims_test.py"), "--control"]))
        vol = os_build_volume() if self.image_exists(OS_BUILDER_IMAGE) else None
        if vol and not self.volume_exists(vol):
            Out.warn(f"no build volume {vol} (this worktree's, os/build.sh volume-name): the ArielOS "
                     "runner's test is not run; 'os/build.sh build' in this worktree makes it")
        elif vol:
            # the ArielOS runner under the image's own busybox (a chroot of this worktree's target)
            for extra, label in (([], "ariel-run-os-test"), (["--control"], "ariel-run-os-test --control")):
                Out.step(f"{label} ({OS_BUILDER_IMAGE}, the image's busybox)")
                step(label, subprocess.call(
                    [self.engine(), "run", "--rm", *self.platform_args(), "--user", "0", "--cap-add", "SYS_ADMIN",
                     "-v", f"{vol}:/build:ro", "-v", f"{ROOT}:/work:ro", OS_BUILDER_IMAGE,
                     "sh", "/work/tools/remote/ariel-run-os-test.sh", *extra]))
        else:
            Out.warn(f"no image {OS_BUILDER_IMAGE}: the ArielOS runner's test is not run")
        dev = self.ensure_dev_image(self.fedora(ask_board=False))
        Out.step(f"building every area in {dev}")
        step("build (every area)", self.container(
            dev, ["bash", "-c", "set -e; " + "; ".join(f"make -s -C {d}" for d in BUILD_ALL)]))
        for label, cmd in CHECKS_DEV:
            Out.step(label)
            step(label, self.container(dev, ["bash", "-c", cmd]))
        mesa = self.ensure_mesa_image()
        for label, cmd in CHECKS_MESA:
            Out.step(f"{label} ({mesa})")
            step(label, self.container(mesa, ["bash", "-c", cmd]))
        Out.rule()
        if failed:
            Out.bad(f"{len(failed)} check(s) failed: {', '.join(failed)}")
            return EXIT_FAIL
        Out.ok("every check passed")
        return EXIT_OK

    def list_plans(self):
        """The plans by area, in two groups; the number of cases in brackets."""
        groups = {False: {}, True: {}}
        for name in plan_names():
            text = plan_path(name).read_text(encoding="utf-8")
            reason = plan_needs_you(text)
            area = name.split("-", 1)[0]
            groups[bool(reason)].setdefault(area, []).append(f"{name} ({len(parse_plan(text)[0])})")
        width = max(len(a) for g in groups.values() for a in g)
        for needs, title in ((False, "Runs on its own (no screen, no sudo):"),
                             (True, "Needs you at the board (the screen, sudo, a locked clock, #!attended):")):
            print(Out.c(title, "bold"))
            for area in sorted(groups[needs]):
                line, col = f"  {area:<{width}}  ", width + 4
                for item in groups[needs][area]:
                    if col + len(item) > 100 and col > width + 4:
                        print(line.rstrip())
                        line, col = " " * (width + 4), width + 4
                    line += item + "  "
                    col += len(item) + 2
                print(line.rstrip())
            print()
        Out.note("ariel test <plan> [case ...]   ·   ariel test --auto   ·   the cases: the plan's file, "
                 "tests/plans/<plan>.tests")
        return EXIT_OK

    def runner_args(self, cases):
        extra = []
        if cases:
            extra += ["--only", ",".join(cases)]
        if getattr(self.a, "keep_going", False):
            extra.append("--keep-going")
        if getattr(self.a, "no_visual", False) or self.ci:
            extra.append("--no-visual")
        lead = getattr(self.a, "lead", None)
        if lead is None and (env("ARIEL_KMS_LEAD") or "").isdigit():
            lead = int(env("ARIEL_KMS_LEAD"))
        if lead and lead > 0:
            extra += ["--lead", str(lead)]
        return extra

    def run_plan(self, plan, cases, upload=True):
        if not plan_path(plan).is_file():
            raise Fail(f"no plan tests/plans/{plan}.tests (ariel test lists them)", EXIT_USAGE)
        text = plan_path(plan).read_text(encoding="utf-8")
        known = [c[0] for c in parse_plan(text)[0]]
        unknown = [c for c in cases if c not in known]
        if unknown:
            raise Fail(f"plan {plan} has no case {', '.join(unknown)} (cases: {', '.join(known)})", EXIT_USAGE)
        reason = plan_needs_you(text)
        if reason and self.ci:
            raise Fail(f"plan {plan} {reason}: not run with --ci", EXIT_USAGE)
        self.require_online()
        if self.system() == "arielos":
            return self.run_plan_os(plan, text, cases, reason, upload)
        if upload:
            self.build_dirs([plan_area_dir(plan)])
            self.upload()
        Out.rule()
        if reason:
            Out.warn(f"plan {plan} {reason}: answer on this terminal, watch the board's monitor")
        Out.step(f"running plan {plan} on the board")
        Out.rule()
        rc = self.remote_tty(" ".join(["bash", "ariel-lab/src/tools/remote/ariel-run.sh", plan,
                                       *self.runner_args(cases)]))
        if rc == 255:
            Out.rule()
            raise Fail("the SSH connection dropped during the run: the board probably froze.\n"
                       "      1) wait ~30 s; if it does not come back, reset the BC-250 with its button\n"
                       "      2) ariel status --wait\n"
                       "      3) ariel logs   (the kernel log of the boot that froze)", EXIT_DROPPED)
        return self.fetch()

    # ---- ArielOS: build with the image's toolchain, deploy only the plan's files, run in sh
    def build_os(self, plan, text, cases):
        """The plan's programs built in OS_BUILDER_IMAGE (os_build_script): a tar of them."""
        area, targets = os_build_targets(plan, text, cases)
        if not self.image_exists(OS_BUILDER_IMAGE):
            raise Fail(f"no image {OS_BUILDER_IMAGE}: the ArielOS toolchain comes from the image "
                       "build (os/README.md)", EXIT_USAGE)
        vol = os_build_volume()
        if not self.volume_exists(vol):
            raise Fail(f"no build volume {vol} (this worktree's, os/build.sh volume-name): the ArielOS "
                       "toolchain comes from 'os/build.sh build' in this worktree", EXIT_USAGE)
        Out.step(f"building {', '.join(f'{area}/{t}' for t in targets)} for ArielOS in "
                 f"{OS_BUILDER_IMAGE} (the image's cross gcc and glibc; the tree is read only)")
        r = subprocess.run([self.engine(), "run", "--rm", *self.platform_args(),
                            "-v", f"{vol}:/build:ro", "-v", f"{ROOT}:/src:ro",
                            OS_BUILDER_IMAGE, "sh", "-c", os_build_script(area, targets)],
                           stdout=subprocess.PIPE)
        if r.returncode or not r.stdout:
            raise Fail("the ArielOS build failed")
        Out.ok(f"built for ArielOS: {', '.join(targets)}")
        return r.stdout

    def upload_os(self, plan, build_tar, data=()):
        commit, stamp = self.deploy_stamp()
        fd, tgz = tempfile.mkstemp(prefix="ariel-upload-", suffix=".tgz")
        os.close(fd)
        try:
            os_upload_tgz(build_tar, plan, stamp, tgz, data)
            Out.step(f"uploading {os.path.getsize(tgz) // 1024} KB ({commit}) to {self.target}")
            if self.scp(tgz, f"{self.target}:ariel-lab-upload.tgz"):
                raise Fail("scp failed")
        finally:
            os.unlink(tgz)
        rc, out = self.remote_out(
            "set -e; mkdir -p ariel-lab/runs; rm -rf ariel-lab/src.new; mkdir ariel-lab/src.new; "
            "gunzip -c ariel-lab-upload.tgz | tar -xf - -C ariel-lab/src.new; "    # busybox tar: no -z
            "rm -rf ariel-lab/src; mv ariel-lab/src.new ariel-lab/src; rm -f ariel-lab-upload.tgz; "
            "cat ariel-lab/src/.ariel-commit")
        if rc:
            raise Fail(f"extraction on the board failed:\n{out}")
        Out.ok(f"on the board (ArielOS) in ~/ariel-lab/src: {out}")

    def run_plan_os(self, plan, text, cases, reason, upload=True):
        refusal = os_refusal(plan, text, cases)
        if refusal:
            raise Fail(refusal, EXIT_USAGE)
        if upload:
            data = os_data_files(plan, text, cases)    # before the build: a missing blob stops here
            self.upload_os(plan, self.build_os(plan, text, cases), data)
        Out.rule()
        if reason:
            Out.warn(f"plan {plan} {reason}")
        Out.step(f"running plan {plan} on the board (ArielOS)")
        Out.rule()
        rc = self.remote_tty(" ".join(["sh", f"ariel-lab/src/{OS_RUNNER}", plan,
                                       *self.runner_args(cases)]))
        if rc == 255:
            Out.rule()
            raise Fail("the SSH connection dropped during the run: the board probably froze.\n"
                       "      1) wait ~30 s; if it does not come back, reset the BC-250 with its button\n"
                       "      2) ariel status --wait", EXIT_DROPPED)
        if rc == 3:
            raise Fail(f"the ArielOS runner refused plan {plan} (above): nothing ran", EXIT_USAGE)
        return self.fetch()

    def cmd_test(self):
        plan, cases = getattr(self.a, "plan", None), list(getattr(self.a, "cases", []) or [])
        upload = not getattr(self.a, "no_upload", False)
        if getattr(self.a, "auto", False):
            if plan:
                raise Fail("--auto runs every plan that runs on its own: give no plan", EXIT_USAGE)
            plans = [n for n in plan_names() if not plan_needs_you(plan_path(n).read_text(encoding="utf-8"))]
            self.require_online()
            if self.system() == "arielos":
                worst = EXIT_OK
                for p in plans:
                    text = plan_path(p).read_text(encoding="utf-8")
                    why = os_refusal(p, text, [])
                    if why:
                        Out.warn(f"skipped on ArielOS: {why}")
                        continue
                    try:
                        worst = max(worst, self.run_plan(p, [], upload))
                    except Fail as e:
                        if e.code in (EXIT_OFFLINE, EXIT_DROPPED):
                            raise
                        Out.bad(f"plan {p}: {e}")
                        worst = max(worst, EXIT_FAIL)
                return worst
            if upload:
                self.build_dirs(sorted({plan_area_dir(p) for p in plans}, key=BUILD_ALL_KEY))
                self.upload()
            worst = EXIT_OK
            for p in plans:
                worst = max(worst, self.run_plan(p, [], upload=False))
            return worst
        if not plan:
            return self.list_plans()
        return self.run_plan(plan, cases, upload)

    def cmd_run(self):
        what = (getattr(self.a, "what", None) or "").lower()
        if what not in RUN_SHORTCUTS:
            print("ariel run [what]:")
            for k, (p, c, d) in RUN_SHORTCUTS.items():
                print(f"  {('ariel run ' + k).strip():<20} {d}  {Out.c(f'({p}: {c})', 'gray')}")
            raise Fail(f"nothing called '{what}'", EXIT_USAGE)
        plan, case, desc = RUN_SHORTCUTS[what]
        if self.ci:
            raise Fail("ariel run uses the screen and sudo: not with --ci", EXIT_USAGE)
        Out.step(f"{desc}: stops the board's graphical session and asks for sudo here")
        return self.run_plan(plan, [case], upload=not getattr(self.a, "no_upload", False))

    def cmd_report(self):
        run = getattr(self.a, "run", None)
        if run and (CAPTURES / run).is_dir():
            return self.show(CAPTURES / run)
        return self.fetch(run)

    def cmd_dev(self):
        cmd = list(getattr(self.a, "dev_cmd", []) or [])
        if cmd and cmd[0] == "--":
            cmd = cmd[1:]
        if getattr(self.a, "mesa", False):
            image = self.ensure_mesa_image()
        else:
            fed = getattr(self.a, "fedora", None) or env("ARIEL_FEDORA") or "44"
            image = self.ensure_dev_image(fed, rebuild=getattr(self.a, "rebuild", False))
        if cmd:
            return self.container(image, cmd)
        return self.container(image, ["bash"], interactive=True)

    def cmd_ssh(self):
        return subprocess.call(["ssh", *self.ssh_opts, "-t", self.target])

    def cmd_desktop(self):
        self.require_online()
        Out.step("giving the board its graphical session back (sudo asks here)")
        return EXIT_OK if self.remote_tty("sudo systemctl isolate graphical.target") == 0 else EXIT_FAIL

    def cmd_logs(self):
        self.require_online()
        self.remote_tty("bash ariel-lab/src/tools/remote/ariel-run.sh --postmortem")
        return self.fetch()

    def cmd_off(self):
        """Power the board running ArielOS off: busybox `poweroff` as the image's login (uid 0,
        os/br2-external/board/arielos/post-build.sh), which sends SIGUSR2 to PID 1; PID 1 stops the
        launcher (its title ended), SSH and the mounts first (os/init/init.c, step 5;
        os/README/board.md, step 7). No sudo: ArielOS has none (Bazzite's `sudo systemctl
        poweroff` until 2026-12-18). Then up to 60 s for SSH to stop answering."""
        user, _ = os_login()
        target, opts = image_target(getattr(self.a, "board", None), user=user, batch=True)

        def answers():
            r = subprocess.run(["ssh", *opts, "-T", target, "echo ok"], stdin=subprocess.DEVNULL,
                               capture_output=True, text=True, encoding="utf-8", errors="replace")
            return r.returncode == 0 and r.stdout.strip() == "ok"
        if not answers():
            raise Fail(f"{target} does not answer over SSH (is ArielOS running?)", EXIT_OFFLINE)
        Out.step(f"powering {target} off (poweroff: PID 1 stops the launcher, SSH and the mounts first)")
        # busybox poweroff returns once PID 1 has the signal; ssh may also end with 255 when the
        # board's SSH stops first
        r = subprocess.run(["ssh", *opts, "-T", target, "poweroff"], stdin=subprocess.DEVNULL,
                           capture_output=True, text=True, encoding="utf-8", errors="replace")
        if r.returncode not in (0, 255):
            raise Fail(f"poweroff on {target} failed (exit {r.returncode}): "
                       f"{(r.stderr or r.stdout).strip() or 'no output'}", EXIT_FAIL)
        deadline = time.time() + 60
        while time.time() < deadline:
            if not answers():
                print()
                Out.ok(f"{target} no longer answers (powered off)")
                return EXIT_OK
            print(".", end="", flush=True)
            time.sleep(3)
        print()
        raise Fail(f"{target} still answers after 60 s (the power-off did not happen)", EXIT_FAIL)

    def live(self):
        """Redrawn status lines: a terminal, and not --ci."""
        return sys.stderr.isatty() and not self.ci

    def cmd_sync(self):
        given = getattr(self.a, "file", None)
        if given:
            efi = Path(given)
        else:
            roots = worktree_roots()
            efi = latest_system_file(roots)
            if not efi:
                raise Fail("no system built yet: no os/out/arielos-*.efi in "
                           + ", ".join(str(r) for r in roots)
                           + ". Build one ('ariel update' builds and sends it) or give the file",
                           EXIT_USAGE)
        return self._sync(efi)

    def cmd_update(self):
        version = OS_VERSION_FILE.read_text(encoding="utf-8").strip() if OS_VERSION_FILE.is_file() else "?"
        efi = OS_DIR / "out" / f"arielos-{version}.efi"
        tree = tree_commit(OS_DIR)
        if tree and tree.endswith("-dirty") and not getattr(self.a, "force", False):
            raise Fail(f"refused before the build: this folder is {tree} (uncommitted changes), and "
                       "the board only takes an image built from a commit. Commit first, or add "
                       "--force", EXIT_FAIL)
        Out.step(f"building ArielOS {version} from this folder (os/build.sh build)")
        bash = git_bash()
        if not bash:
            raise Fail("the image build needs bash (Windows: Git for Windows)", EXIT_USAGE)
        CAPTURES.mkdir(exist_ok=True)
        if run_build([bash, str(OS_DIR / "build.sh"), "build"], CAPTURES / "os-build.log", self.live()):
            raise Fail(f"the image build failed: the board was not touched "
                       f"(the build's output: {CAPTURES / 'os-build.log'})")
        return self._sync(efi)

    def _send(self, argv, load, decide=None):
        """ssh with load(the board's lines)'s bytes (the file) on its stdin; its exit code. Nothing is written, and no bar drawn,
        before the board's script says 'ARIEL-UPDATE: the running system is': until then ssh may
        be asking for the password (it reads that from the console, not from stdin). Then
        decide(the board's lines) gives None to go on ('go', then the file) or a Fail: 'stop' is
        written, the board's script ends with nothing received, and the Fail is raised. The lines
        the board prints go to stdout, above the bar."""
        prog = Progress(0, self.live())
        ready, ended = threading.Event(), threading.Event()
        said = []                                  # the board's lines, for the verdict
        p = subprocess.Popen(argv, stdin=subprocess.PIPE, stdout=subprocess.PIPE)

        def reader():
            for raw in iter(p.stdout.readline, b""):
                line = raw.decode("utf-8", errors="replace").rstrip("\r\n")
                prog.print_above(line)
                said.append(line)
                if line.startswith("ARIEL-UPDATE: the running system is"):
                    ready.set()
            ended.set()

        t = threading.Thread(target=reader, daemon=True)
        t.start()
        while not ready.is_set() and not ended.is_set():
            ready.wait(0.1)
        if not ready.is_set():
            # ssh ended before the board's script started: no session, not ArielOS, ...
            try:
                p.stdin.close()
            except OSError:
                pass
            rc = p.wait()
            t.join()
            return rc, False, said
        refusal, data = decide(list(said)) if decide else None, b""
        if not refusal:
            try:
                data = load(list(said))
            except Fail as e:
                refusal = e
        try:
            p.stdin.write(b"stop\n" if refusal else b"go\n")
            if refusal:
                p.stdin.close()
        except OSError:
            pass                                   # ssh went away: its exit code tells
        if refusal:
            p.wait()
            t.join()
            raise refusal
        # The bytes counted are those handed to ssh (its buffer is small): 100 % means "all
        # handed over"; the board's ariel-update lines that follow are the real confirmation.
        sent = 0
        prog.total = len(data)
        prog.t0 = time.monotonic()                 # the rate counts from the first byte, not the password
        prog.advance(0, force=True)
        try:
            for at in range(0, len(data), 1 << 20):
                block = data[at:at + (1 << 20)]
                p.stdin.write(block)
                sent += len(block)
                prog.advance(sent)
            p.stdin.close()
        except OSError:
            pass                                   # ssh went away: its exit code tells
        prog.finish()
        rc = p.wait()
        t.join()
        return rc, True, said

    def _forward(self, said, image, efi):
        """The board only moves forward: None to install, or the refusal's Fail (forward_refusal,
        judged in the repository holding the image's folder). --force passes, said in one line."""
        stamped, board = board_commit_said(said)
        dropped = []
        if stamped and board is None:
            why = "the board's script did not say its commit"
        else:
            why, dropped = forward_refusal(board if stamped else None, image, efi.resolve().parent)
        has = board if stamped else "no stamp"
        if why is None:
            if not stamped:
                Out.warn(f"the board's image has no commit stamp ({IMAGE_STAMP}: built before 2026-12-17): "
                         f"accepted this once; installing {image}")
            elif dropped:
                Out.warn(f"the board drops {len(dropped)} commit(s) that never landed on main: "
                         f"{shown_commits(dropped)}; installing {image} over the board's {board}")
            else:
                Out.ok(f"the image {image} contains the board's {board}")
            return None
        if getattr(self.a, "force", False):
            Out.warn(f"--force: installing {image or 'an unstamped image'} over the board's {has or 'empty stamp'} "
                     f"although {why}")
            return None
        return Fail(f"refused: the board has {has or 'an empty stamp'}, the image has {image or 'no stamp'}: {why}. "
                    "Nothing was sent; the board is as it was. To proceed: build from current main "
                    "('ariel update' in a folder holding main) and sync that, or add --force to install "
                    "this image anyway", EXIT_FAIL)

    def _sync(self, efi):
        """Send a system file to the board running ArielOS and run ariel-update there."""
        efi = Path(efi)
        size, sha = update_file_facts(efi)
        built = datetime.fromtimestamp(efi.stat().st_mtime).isoformat(sep=" ", timespec="minutes")
        Out.step(f"{efi}: {size} bytes, written {built}, SHA-256 {sha}")
        user, password = os_login()
        target, opts = image_target(getattr(self.a, "board", None), user=user, batch=self.ci)
        u, h = target.rsplit("@", 1)
        reboot = getattr(self.a, "reboot", False)
        fonts = boot_fonts(efi)
        script = update_remote_script(efi.name, sha, reboot, size if fonts else None)
        if not fonts:
            Out.warn(f"no {efi.with_suffix('.fonts').name} beside it (built before 2026-12-28): the fonts on the "
                     "board's boot partition are not checked")
        image = image_commit_stamp(efi)
        Out.step(f"the image's commit: {image if image else 'none (no ' + efi.with_suffix('.commit').name + ')'}")
        if not self.env_from:
            Out.note("  (no .env in this repository's folders: copy .env.example to .env and set ARIEL_BC_HOST)")
        Out.step(f"sending it to {target} and running ariel-update there")
        Out.note(f"  (a password asked here is the image's default login's: {password}; a key in the "
                 "pendrive's ARIEL/authorized_keys turns it off)")
        Out.rule()
        rc, ready, said = self._send(["ssh", *opts, "-T", target, script],
                                     lambda lines: update_tar(efi, fonts, lines) if fonts else efi.read_bytes(),
                                     decide=lambda lines: self._forward(lines, image, efi))
        Out.rule()
        # The verdict is ariel-update's own last word (rootfs-overlay/usr/bin/ariel-update): "done:"
        # after the swap, "nothing to do:" when the boot partition already holds this system. With
        # --reboot the board goes down right after "done:", so ssh may end with 255 then; without
        # it a 255 after "done:" is a session lost after the swap and its sync: the swap holds.
        done = any(l.startswith("ARIEL-UPDATE: done:") for l in said)
        same = any(l.startswith("ARIEL-UPDATE: nothing to do:") for l in said)
        if done and rc in (0, 255):
            if rc == 255 and not reboot:
                Out.warn("the SSH session ended after ariel-update said 'done': the swap was made")
            if reboot:
                Out.ok("updated; the board is rebooting into the new system (it boots ArielOS by itself "
                       "since 2026-11-25, os/README/boot-system.md)")
            else:
                Out.ok("updated: the new system starts at the board's next boot from the pendrive")
            return EXIT_OK
        if same and rc == 0:
            Out.ok("nothing to do: the board's pendrive already holds this system")
            return EXIT_OK
        if not ready:                              # nothing was sent: the board is as it was
            if rc == 255:
                raise Fail(f"no SSH session on '{target}': nothing was sent, the old system is in "
                           f"place. Check: the board is on and booted from the pendrive (ArielOS, "
                           f"not Bazzite), the password or the key; a pendrive written again has a "
                           f"new host key: ssh-keygen -R {h}.{u}", EXIT_OFFLINE)
            if rc == UPDATE_NOT_ARIELOS:
                raise Fail(f"'{target}' answers but has no ariel-update: it is not ArielOS, or its "
                           "image is older than 2026-11-22 (write the pendrive once, "
                           "os/README/board.md). Nothing was sent; the board is as it was")
            raise Fail(f"the board's script did not start (ssh exit {rc}): nothing was sent, the "
                       "old system is in place")
        if rc == 255:
            raise Fail("the SSH session ended during the transfer or the swap: whether the new "
                       "system is in place is not known. Run 'ariel sync' again: ariel-update puts "
                       "back a cut swap, and says 'nothing to do' if the new system is there",
                       EXIT_DROPPED)
        if rc == UPDATE_NO_ROOM:
            raise Fail("the board's /tmp (RAM) did not take the file; the old system is in place")
        if rc:
            raise Fail(f"ariel-update refused (exit {rc}): the old system is in place")
        raise Fail("ariel-update ended with 0 but said neither 'done' nor 'nothing to do': "
                   "the result is not known")

    def cmd_hot(self):
        """ariel-run (or with --launcher the launcher) built by the image's recipe (os/build.sh hot,
        hot-launcher) and swapped on the board running ArielOS, no image and no reboot; --restore
        puts the image's own back (hot_remote_script, hot_launcher_script)."""
        restore = getattr(self.a, "restore", False)
        launcher = getattr(self.a, "launcher", False)
        what_built, build_target = ("the launcher", "hot-launcher") if launcher else ("ariel-run", "hot")
        hot_dir = HOT_LAUNCHER_DIR if launcher else HOT_DIR
        if not restore and not getattr(self.a, "no_build", False):
            Out.step(f"building {what_built} from this folder by the image's recipe (os/build.sh {build_target})")
            bash = git_bash()
            if not bash:
                raise Fail("the build needs bash (Windows: Git for Windows)", EXIT_USAGE)
            CAPTURES.mkdir(exist_ok=True)
            log = CAPTURES / f"os-{build_target}.log"
            started = time.monotonic()
            if run_build([bash, str(OS_DIR / "build.sh"), build_target], log, self.live()):
                raise Fail(f"the build failed: the board was not touched (the build's output: {log})")
            # the commit the build came from: os/build.sh writes COMMIT beside the files (the tree's
            # git describe --always --dirty; none when the tree's commit changed during the build)
            stamp = hot_dir / "COMMIT"
            desc = stamp.read_text(encoding="utf-8").strip() if stamp.is_file() else "unknown"
            Out.step(f"built {desc} in {time.monotonic() - started:.0f} s")
        files = [] if restore else hot_files(hot_dir, (HOT_LAUNCHER_FILE,) if launcher else HOT_FILES)
        commit = "unknown"
        if not restore:
            stamp = hot_dir / "COMMIT"
            commit = stamp.read_text(encoding="utf-8").strip() if stamp.is_file() else "unknown"
            if not re.match(r"^[0-9A-Za-z._-]{1,64}$", commit):
                commit = "unknown"
        for name, data, sha in files:
            Out.step(f"{hot_dir / name}: {len(data)} bytes, SHA-256 {sha} (from {commit})")
        user, _ = os_login()
        target, opts = image_target(getattr(self.a, "board", None), user=user, batch=True)
        shas = None if restore else [s for _, _, s in files]
        options = [] if launcher else [n for n, _, _ in files if n not in HOT_FILES]
        if launcher:
            script = hot_launcher_script(shas[0] if shas else None, commit)
            stdin = b"" if restore else files[0][1]
        else:
            script = hot_remote_script(shas, commit, options)
            stdin = b"" if restore else hot_tar(files)
        what = f"putting the image's {what_built} back on" if restore else f"swapping {what_built} on"
        Out.step(f"{what} {target}" + (", then the running launcher ended and started again" if launcher else ""))
        r = subprocess.run(["ssh", *opts, "-T", target, script], input=stdin, capture_output=True)
        said = r.stdout.decode("utf-8", errors="replace").splitlines()
        for line in said:
            print("  " + line)
        if launcher:
            ok, what = hot_launcher_verdict(r.returncode, said, shas[0] if shas else None)
        else:
            ok, what = hot_verdict(r.returncode, said, shas, options)
        if ok:
            Out.ok(what)
            return EXIT_OK
        err = r.stderr.decode("utf-8", errors="replace").strip()
        code = (EXIT_USAGE if r.returncode in (HOT_TITLE_RUNNING, HOT_NO_LAUNCHER)
                else EXIT_OFFLINE if r.returncode == 255 else EXIT_FAIL)
        raise Fail(what + (f" ({err})" if err and r.returncode else ""), code)

    def cmd_log(self):
        """The launcher log of the board running ArielOS, live (ariel-logcat over SSH), into a file
        until the board ends the stream or Ctrl+C; the path is printed at the start and the end."""
        out = log_out_path(getattr(self.a, "out", None))
        user, _ = os_login()
        target, opts = image_target(getattr(self.a, "board", None), user=user, batch=True)
        out.parent.mkdir(parents=True, exist_ok=True)
        Out.step(f"the launcher log of {target} -> {out} (Ctrl+C ends it)")
        stopped = False
        with open(out, "wb") as f:
            p = subprocess.Popen(["ssh", *opts, "-T", target, LOGCAT], stdout=f, stderr=subprocess.PIPE)
            try:
                _, err = p.communicate()
            except KeyboardInterrupt:
                stopped = True
                p.terminate()
                _, err = p.communicate()
        size = out.stat().st_size if out.is_file() else 0
        err = (err or b"").decode("utf-8", errors="replace").strip()
        tail = b""
        if size:
            with open(out, "rb") as f:
                f.seek(max(0, size - 256))
                tail = f.read()
        ok, what = log_verdict(p.returncode, stopped, tail)
        if ok:
            Out.ok(f"{size} bytes in {out} ({what})")
            return EXIT_OK
        raise Fail(f"{what}" + (f" ({err})" if err else "") + f"; what came: {size} bytes in {out}",
                   EXIT_OFFLINE if p.returncode == 255 else EXIT_FAIL)

    def cmd_frame(self):
        """The shown frame of a running ariel-run --pad-control: `frame` sent over SSH, the file
        fetched into private/frames/nav/<run>/ (a title's content: never committed), the board's
        copy deleted, the PNG made by texc --detile --scale in ariel-mesa, then the fetched .bin and
        .txt deleted (only the PNG stays; kept if texc fails). Each frame adds a line to the run's
        route.txt (status before it, --note); a new run's folder first drops the oldest beyond
        NAV_KEEP. Only the path is printed (the agent looks at it for navigation only:
        sdk/PROPOSAL-scripted-input.md section 3)."""
        sock = self.a.sock
        m = FRAME_SOCK_RE.fullmatch(sock)
        if not m:
            raise Fail(f"not a --pad-control socket: {sock} (/tmp/ariel-ctl-<pid>/sock)", EXIT_USAGE)
        runner, run = self.a.runner, self.a.run or f"ctl-{m.group(1)}"
        if not re.fullmatch(r"[A-Za-z0-9._/-]+", runner) or not re.fullmatch(r"[A-Za-z0-9._-]+", run) or run in (".", "..") or \
                not re.fullmatch(r"[0-9]+x[0-9]+", self.a.scale):
            raise Fail("--runner, --run or --scale holds characters it may not", EXIT_USAGE)
        self.require_online()
        _, st = self.remote_out(f"{runner} --send {sock} status")
        status = st.splitlines()[-1].strip() if st else ""
        rc, out = self.remote_out(f"{runner} --send {sock} frame")
        f = parse_frame_reply(out.splitlines()[-1] if out else "", sock)
        remote_txt = f["path"][:-4] + ".txt"
        nav = ROOT / "private" / "frames" / "nav"
        dest = nav / run
        new_run = not dest.is_dir()            # the rotation waits for this run's first PNG
        dest.mkdir(parents=True, exist_ok=True)
        if new_run:
            nav_mark(dest)
        local = dest / f"{f['name']}.bin"
        try:
            for src, dst in ((f["path"], local), (remote_txt, dest / f"{f['name']}.txt")):
                if self.scp(f"{self.target}:{src}", str(dst)):
                    raise Fail(f"could not fetch {src}")
        finally:
            self.remote_out(f"rm -f {f['path']} {remote_txt}")
        png = self.frame_png(f, run)
        with open(dest / "route.txt", "a", encoding="utf-8") as r:
            r.write(route_line(f, png.name, status, self.a.note))
        if new_run:
            self.nav_rotate_note(nav, run)
        print(f"  {png}")
        Out.note(f"  {f['name']}: {f['w']}x{f['h']} {f['layout']}, {f['bytes']} bytes, copied by the flip "
                 f"worker in {f['copy_ms']} ms")
        return EXIT_OK

    def frame_png(self, f, run):
        """private/frames/nav/<run>/<name>.bin, fetched, made <name>.png by texc --detile --scale in
        ariel-mesa (`frame` and `frames`); then the .bin and its .txt deleted (kept if texc fails).
        Returns the PNG's path."""
        dest = ROOT / "private" / "frames" / "nav" / run
        local = dest / f"{f['name']}.bin"
        if local.stat().st_size != f["bytes"]:
            raise Fail(f"{local}: {local.stat().st_size} bytes, the frame says {f['bytes']}")
        image = self.ensure_mesa_image()
        private = (ROOT / "private").resolve()    # a worktree's private/ is a junction to main's
        png = f"{f['name']}.png"
        inside = f"/work/private/frames/nav/{run}"
        cmd = (f"[ -x texc ] || make texc >/dev/null && ./texc --detile {inside}/{f['name']}.bin {f['w']} {f['h']} "
               f"{f['layout']} {f['pitch']} {f['pf']} {inside}/{png} --scale {self.a.scale} >/dev/null")
        if self.container(image, ["sh", "-c", cmd], workdir="/work/tools/texc",
                          mounts=((private, "/work/private"),) if private != ROOT / "private" else ()):
            raise Fail(f"texc --detile failed in {image} ({local} kept)")
        if not (dest / png).is_file():
            raise Fail(f"texc --detile made no {dest / png} ({local} kept)")
        local.unlink()
        (dest / f"{f['name']}.txt").unlink(missing_ok=True)
        return dest / png

    @staticmethod
    def nav_rotate_note(nav, run):
        for gone in nav_rotate(nav, run):
            Out.note(f"  private/frames/nav/{gone}: deleted (only the last {NAV_KEEP} runs are kept)")

    def cmd_frames(self):
        """The frames an ariel-run --pad-script run kept in /tmp/ariel-script-<pid>/: each
        frame-<n>.bin and .txt fetched into private/frames/nav/<run>/ (a title's content: never
        committed), the fields read from the .txt, the board's directory removed once every frame
        is fetched, then each made a PNG as `frame` does. Only the paths are printed."""
        m = FRAMES_DIR_RE.fullmatch(self.a.dir)
        if not m:
            raise Fail(f"not a --pad-script frame directory: {self.a.dir} (/tmp/ariel-script-<pid>/)", EXIT_USAGE)
        d = f"/tmp/ariel-script-{m.group(1)}"
        run = self.a.run or f"script-{m.group(1)}"
        if not re.fullmatch(r"[A-Za-z0-9._-]+", run) or run in (".", "..") or \
                not re.fullmatch(r"[0-9]+x[0-9]+", self.a.scale):
            raise Fail("--run or --scale holds characters it may not", EXIT_USAGE)
        self.require_online()
        rc, out = self.remote_out(f"ls -1A -- {d}")
        if rc:
            raise Fail(f"{d} on the board: {out or 'cannot be listed'}")
        names, other = frames_listing(out.splitlines())
        if other:
            raise Fail(f"{d} holds more than frame-<n>.bin / .txt pairs ({' '.join(other)}); is the run still "
                       f"writing one? Nothing fetched, nothing deleted")
        nav = ROOT / "private" / "frames" / "nav"
        dest = nav / run
        new_run = not dest.is_dir()            # the rotation waits for this run's first PNG
        frames = []
        if names:
            dest.mkdir(parents=True, exist_ok=True)
            if new_run:
                nav_mark(dest)
        for name in names:
            for ext in ("bin", "txt"):
                if self.scp(f"{self.target}:{d}/{name}.{ext}", str(dest / f"{name}.{ext}")):
                    raise Fail(f"could not fetch {d}/{name}.{ext} (the board's directory kept)")
            f = parse_frame_txt((dest / f"{name}.txt").read_text(encoding="utf-8", errors="replace").strip(), name)
            if (dest / f"{name}.bin").stat().st_size != f["bytes"]:
                raise Fail(f"{dest / name}.bin: {(dest / f'{name}.bin').stat().st_size} bytes, its .txt says "
                           f"{f['bytes']} (the board's directory kept)")
            frames.append(f)
        files = " ".join(f"{d}/{n}.{e}" for n in names for e in ("bin", "txt"))
        rc, out = self.remote_out(f"rm -f -- {files} && rmdir -- {d}" if files else f"rmdir -- {d}")
        if rc:
            Out.note(f"  {d}: not removed on the board ({out or 'exit ' + str(rc)})")
        if not frames:
            Out.note(f"  {d}: no frame in it")
            return EXIT_OK
        for f in frames:
            print(f"  {self.frame_png(f, run)}")
            if new_run:
                self.nav_rotate_note(nav, run)
                new_run = False
        return EXIT_OK

    def cmd_upload(self):
        self.upload()
        return EXIT_OK


def BUILD_ALL_KEY(d):
    return BUILD_ALL.index(d) if d in BUILD_ALL else len(BUILD_ALL)


def git_bash():
    """The bash that runs os/build.sh. On Windows Git for Windows' own, found from git: a bare
    "bash" can be WSL's System32 bash.exe, which has no docker (os/build.ps1)."""
    if os.name != "nt":
        return shutil.which("bash")
    git = shutil.which("git")
    d = Path(git).resolve().parent if git else None
    while d and d != d.parent:
        if (d / "bin" / "bash.exe").is_file():
            return str(d / "bin" / "bash.exe")
        d = d.parent
    return None


def os_build_volume():
    """This worktree's ArielOS build volume, named by os/build.sh itself (`build.sh volume-name`):
    one volume per worktree, ariel-os-build on main (os/README/build.md). The rule lives only in
    build.sh; until 2026-12-17 this file named ariel-os-build for every worktree."""
    bash = git_bash()
    if not bash:
        raise Fail("naming the ArielOS build volume needs bash (Windows: Git for Windows)", EXIT_USAGE)
    r = subprocess.run([bash, str(OS_DIR / "build.sh"), "volume-name"], stdout=subprocess.PIPE,
                       stderr=subprocess.DEVNULL)
    name = r.stdout.decode("utf-8", "replace").strip() if isinstance(r.stdout, bytes) else ""
    # Docker's volume names: [a-zA-Z0-9][a-zA-Z0-9_.-]*
    if r.returncode or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_.-]*", name):
        raise Fail(f"os/build.sh volume-name failed (exit {r.returncode}, {name!r})")
    return name


def copy_to_clipboard(text):
    """Windows clip, macOS pbcopy, Linux wl-copy / xclip / xsel; False when none is there."""
    if os.name == "nt":
        cands = [(["clip"], text.encode("utf-16"))]          # clip reads UTF-16 with its BOM
    elif sys.platform == "darwin":
        cands = [(["pbcopy"], text.encode("utf-8"))]
    else:
        cands = [(["wl-copy"], None), (["xclip", "-selection", "clipboard"], None), (["xsel", "-ib"], None)]
        cands = [(c, text.encode("utf-8")) for c, _ in cands]
    for cmd, data in cands:
        if shutil.which(cmd[0]):
            try:
                return subprocess.run(cmd, input=data, timeout=5).returncode == 0
            except (OSError, subprocess.SubprocessError):
                return False
    return False


# ---------------------------------------------------------------- arguments and the menu

def common_options(top):
    """The options every command takes, before or after its name. A subcommand's copy has no
    default (SUPPRESS), so it never overwrites a value given before the subcommand."""
    p = argparse.ArgumentParser(add_help=False)
    kw = {} if top else {"default": argparse.SUPPRESS}
    p.add_argument("--board", metavar="USER@HOST", help="the board (default: ARIEL_BC_* in .env)", **kw)
    p.add_argument("--ci", action="store_true", help="no menu, no question, no clipboard (also CI=true)", **kw)
    p.add_argument("--no-color", action="store_true", help="plain text", **kw)
    p.add_argument("--no-clipboard", action="store_true", help="do not copy report.md", **kw)
    return p


def build_parser():
    common = common_options(top=False)

    runopts = argparse.ArgumentParser(add_help=False)
    runopts.add_argument("--no-upload", action="store_true", help="run what is on the board, no build or upload")
    runopts.add_argument("--keep-going", action="store_true", help="go on after a failed case")
    runopts.add_argument("--no-visual", action="store_true", help="skip the visual questions (those cases: UNVERIFIED)")
    runopts.add_argument("--lead", type=int, metavar="N", help="seconds of countdown before a screen case (ARIEL_KMS_LEAD)")

    p = argparse.ArgumentParser(prog="ariel", parents=[common_options(top=True)], description="Project Ariel's command line.",
                                epilog="ariel <command> --help for one command; tools/README.md for the bench.")
    sub = p.add_subparsers(dest="command", metavar="<command>")

    s = sub.add_parser("run", parents=[common, runopts], help="the console, the demo or a sample on screen")
    s.add_argument("what", nargs="?", default="", help=", ".join(k for k in RUN_SHORTCUTS if k))
    s = sub.add_parser("build", parents=[common], help="build in the container")
    s.add_argument("area", nargs="?", help="an area, a plan or a folder (every area with none)")
    sub.add_parser("check", parents=[common], help="every CPU check, no board")
    s = sub.add_parser("test", parents=[common, runopts], help="list or run the board's test plans")
    s.add_argument("plan", nargs="?", help="a plan (tests/plans/<plan>.tests); none lists them")
    s.add_argument("cases", nargs="*", help="only these cases")
    s.add_argument("--auto", action="store_true", help="every plan that runs on its own")
    s = sub.add_parser("report", parents=[common], help="the latest report (or one run's)")
    s.add_argument("run", nargs="?", help="a run id (captures/<run>, or on the board)")
    s = sub.add_parser("dev", parents=[common], help="a shell or a command in the container")
    s.add_argument("--mesa", action="store_true", help="the ariel-mesa image (shaderc, RADV references, texc)")
    s.add_argument("--fedora", metavar="N", help="the ariel-dev Fedora version")
    s.add_argument("--rebuild", action="store_true", help="rebuild the ariel-dev image")
    s.add_argument("dev_cmd", metavar="command", nargs=argparse.REMAINDER,
                   help="the command (none: an interactive shell)")
    s = sub.add_parser("status", parents=[common], help="the board: connection, versions, sudo, image")
    s.add_argument("--wait", action="store_true", help="wait until it answers (up to 5 min)")
    sub.add_parser("ssh", parents=[common], help="a terminal on the board")
    sub.add_parser("desktop", parents=[common], help="give the board its graphical session back")
    sub.add_parser("logs", parents=[common], help="the kernel log of the boot that froze")
    sub.add_parser("off", parents=[common], help="power the board off")
    s = sub.add_parser("sync", parents=[common],
                       help="ArielOS on the pendrive replaced by the last system built (ariel-update)")
    s.add_argument("file", nargs="?", help="a system file to send as it is (default: the newest "
                                           "os/out/arielos-*.efi of this repository's folders)")
    s.add_argument("--reboot", action="store_true", help="reboot the board after the swap")
    force_help = ("install even when the image is unstamped, -dirty or lacks a commit the "
                  "board ran that landed on main (the board only moves forward otherwise)")
    s.add_argument("--force", action="store_true", help=force_help)
    s = sub.add_parser("update", parents=[common],
                       help="build ArielOS from this folder (os/build.sh build), then sync it")
    s.add_argument("--reboot", action="store_true", help="reboot the board after the swap")
    s.add_argument("--force", action="store_true", help=force_help)
    s = sub.add_parser("hot", parents=[common],
                       help="ariel-run from this folder swapped on the board running ArielOS, "
                            "no image, until its next boot (os/build.sh hot)")
    s.add_argument("--no-build", action="store_true", help="send the last os/out/hot/ build as it is")
    s.add_argument("--restore", action="store_true", help="put the image's own ariel-run (or launcher) back")
    s.add_argument("--launcher", action="store_true",
                   help="the launcher instead of ariel-run (os/build.sh hot-launcher), then ended so "
                        "PID 1 starts the new one; refused while a title runs")
    s = sub.add_parser("log", parents=[common],
                       help="the launcher log of the board running ArielOS, live, into private/logs/")
    s.add_argument("--out", metavar="FILE", help="write here instead (outside private/: title names "
                                                 "in the log are then yours to keep out of git)")
    s = sub.add_parser("frame", parents=[common],
                       help="the shown frame of a running ariel-run --pad-control, to a PNG in "
                            "private/frames/nav/<run>/, a line in its route.txt; the last 5 runs kept")
    s.add_argument("sock", help="the run's socket, /tmp/ariel-ctl-<pid>/sock (its log prints it)")
    s.add_argument("--scale", default="480x270", metavar="WxH", help="the PNG's size (box filter; default 480x270)")
    s.add_argument("--run", metavar="NAME", help="the folder under private/frames/nav/ (default ctl-<pid>)")
    s.add_argument("--note", default="", metavar="TEXT",
                   help="the command sent before this frame and why, written to the run's route.txt")
    s.add_argument("--runner", default=FRAME_RUNNER_DEFAULT, metavar="PATH",
                   help=f"the board's ariel-run that sends the command (default {FRAME_RUNNER_DEFAULT})")
    s = sub.add_parser("frames", parents=[common],
                       help="the frames an ariel-run --pad-script run kept, to PNGs in private/frames/nav/<run>/; "
                            "the board's directory removed")
    s.add_argument("dir", help="the run's frame directory, /tmp/ariel-script-<pid>/ (its log's first "
                               "[pad-script] line names it)")
    s.add_argument("--scale", default="480x270", metavar="WxH", help="the PNGs' size (box filter; default 480x270)")
    s.add_argument("--run", metavar="NAME", help="the folder under private/frames/nav/ (default script-<pid>)")
    sub.add_parser("upload", parents=[common])   # hidden: build nothing, only upload the tree
    # keep the hidden command out of the help listing
    sub._choices_actions = [a for a in sub._choices_actions if a.dest != "upload"]
    return p


MENU = [
    ("run", "the console: the launcher with your titles", ["run"]),
    ("run demo", "the launcher with the Triangle and the Cube", ["run", "demo"]),
    ("run <sample>", "a sample on screen: hello, triangle, cube, cubes", None),
    ("test", "list the board's test plans, then run one", None),
    ("check", "every CPU check, no board", ["check"]),
    ("report", "the latest report", ["report"]),
    ("status", "the board: connection, versions", ["status"]),
    ("desktop", "give the board its graphical session back", ["desktop"]),
    ("off", "power the board off", ["off"]),
]


def menu(parser):
    print(Out.c("Project Ariel", "bold"))
    for i, (name, desc, _) in enumerate(MENU, 1):
        print(f"  {i}  {name:<14} {Out.c(desc, 'gray')}")
    print(f"  0  {'exit':<14}")
    try:
        choice = input("> ").strip()
        if not choice.isdigit() or not 1 <= int(choice) <= len(MENU):
            return None
        name, _, argv = MENU[int(choice) - 1]
        if name == "run <sample>":
            sample = input("sample (hello, triangle, cube, cubes): ").strip()
            argv = ["run", sample]
        elif name == "test":
            Ariel(parser.parse_args(["test"])).list_plans()
            plan = input("plan (empty: back): ").strip()
            if not plan:
                return None
            argv = ["test"] + plan.split()
    except (EOFError, KeyboardInterrupt):
        print()
        return None
    print(Out.c(f"  ariel {' '.join(argv)}", "gray"))
    return argv


def main(argv=None):
    parser = build_parser()
    argv = sys.argv[1:] if argv is None else argv
    setup_output("--no-color" in argv or "--ci" in argv or bool(env("CI")))
    if not argv:
        if sys.stdin.isatty() and not env("CI"):
            argv = menu(parser)
            if not argv:
                return EXIT_OK
        else:
            parser.print_help()
            return EXIT_OK
    args = parser.parse_args(argv)
    if not args.command:
        parser.print_help()
        return EXIT_OK
    app = Ariel(args)
    try:
        return getattr(app, f"cmd_{args.command}")()
    except Fail as e:
        Out.bad(str(e))
        return e.code
    except FileNotFoundError as e:
        Out.bad(f"'{e.filename}' is not installed or not on PATH (ssh, scp: OpenSSH; docker or podman)")
        return EXIT_USAGE
    except KeyboardInterrupt:
        print()
        return EXIT_FAIL


if __name__ == "__main__":
    sys.exit(main())

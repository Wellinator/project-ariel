#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - ariel-system-update against local HTTPS servers (sdk/PROPOSAL-system-update.md, steps 4 and 5)
and against folders in place of the USB drives (sdk/PROPOSAL-system-update-usb.md, step 1).

    python3 -I system_update_test.py [--helper P] [--certs P] [--source F] [--no-mutants] [--only NAME]    (from shell/)

Every server is on 127.0.0.1, at a port the kernel picks, with certificates update_certs makes at the
start under a CA of the test; the helper is pointed there by its test options. Nothing leaves the
machine but one name lookup, of "ariel-update.invalid" (a name that never exists, RFC 6761 6.4),
which passes with or without a network; the case with no way to a host makes a network namespace of
its own. "install" runs a stand-in for ariel-update (--update-program), and in one case the real one of the
image's overlay on a folder in place of the boot partition. The cases are independent (their own servers and folders)
and run in parallel. Each judges the end line, the exit code, that the output is the protocol's, and
what the download folder holds.

The USB cases (c_usb_*) give the program a folder with usb0 .. usb7 (--drives), and compare each file of it before
and after every run. The program runs there with SHIM preloaded: a socket(2) kills it, by a seccomp filter, so glibc's
own calls count too; each open and a start of libcurl are written down; and a read of one file can be slow, or fail
with EIO from an offset on. That stands for a drive pulled out as read(2) returns it: what the kernel does before (how
long the read waits, what comes from the page cache, what a file system says of a name it can no longer look up) is
not tested here.

Controls: each way the helper could be wrong is made in a copy of its source (MUTANTS: one text
replaced, which must be there exactly once), built, and run on the case that must see it.
"""
import argparse
import concurrent.futures as cf
import errno
import fcntl
import hashlib
import http.server
import os
import re
import shutil
import signal
import socket
import ssl
import stat
import struct
import subprocess
import sys
import tempfile
import threading
import time

LATEST = "/latest/download/arielos-update.txt"
EFI = b"MZ" + bytes((i * 7 + i // 251) & 255 for i in range(300_000))
STATUS = ("update none min-version data-version ready network resolve server http certificate clock redirect "
          "manifest size hash not-efi room busy version cancelled io usage installed no-file refused "
          "no-update no-manifest no-system drive-lost").split()
OVERLAY = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../os/br2-external/board/arielos/rootfs-overlay")


# preloaded in the USB cases. SHIM_LOG: where it writes; SHIM_READ=<end of a path>:<offset>:<ms>: that file is read
# 10000 bytes at a time, <ms> apart, and from <offset> on (-1: never) the read fails with EIO. x86-64, as the board
SHIM = r"""
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <unistd.h>
static int out = -1, ms;
static long at = -1;
static char name[128];
__attribute__((constructor)) static void start(void)
{
	const char *log = getenv("SHIM_LOG"), *rd = getenv("SHIM_READ");
	struct sock_filter f[] = {
		BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_socket, 1, 0),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_socketpair, 0, 1),
		BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS),
		BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW) };
	struct sock_fprog p = { 5, f };
	if (rd && sscanf(rd, "%127[^:]:%ld:%d", name, &at, &ms) != 3)
		abort();
	out = open(log, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
	if (out < 0 || prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) || prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &p))
		abort();
}
static int opened(int dir, const char *path, int flags, int mode)
{
	const int fd = syscall(SYS_openat, dir, path, flags, mode), e = errno;
	char link[64], in[4096] = "";
	if (out >= 0) {
		if (path[0] != '/' && dir != AT_FDCWD) {
			snprintf(link, sizeof(link), "/proc/self/fd/%d", dir);
			if (readlink(link, in, sizeof(in) - 1) < 0)
				abort();
			strcat(in, "/");
		}
		dprintf(out, "open %d %s%s\n", flags, in, path);
	}
	errno = e;
	return fd;
}
#define MODE int mode = 0; if (flags & O_CREAT) { va_list a; va_start(a, flags); mode = va_arg(a, int); va_end(a); }
int open(const char *p, int flags, ...) { MODE return opened(AT_FDCWD, p, flags, mode); }
int open64(const char *p, int flags, ...) { MODE return opened(AT_FDCWD, p, flags, mode); }
int openat(int d, const char *p, int flags, ...) { MODE return opened(d, p, flags, mode); }
int openat64(int d, const char *p, int flags, ...) { MODE return opened(d, p, flags, mode); }
long curl_global_init(long flags)
{
	dprintf(out, "curl\n");
	return ((long (*)(long))dlsym(RTLD_NEXT, "curl_global_init"))(flags);
}
ssize_t read(int fd, void *b, size_t n)
{
	char link[64], to[4096] = "";
	snprintf(link, sizeof(link), "/proc/self/fd/%d", fd);
	const ssize_t l = name[0] ? readlink(link, to, sizeof(to) - 1) : 0, end = strlen(name);
	if (l > end && !strcmp(to + l - end, name)) {
		const long pos = lseek(fd, 0, SEEK_CUR);
		n = n < 10000 ? n : 10000;
		if (at >= 0 && pos >= at) {
			errno = EIO;
			return -1;
		}
		if (at >= 0 && n > (size_t)(at - pos))
			n = at - pos;
		usleep(ms * 1000);
	}
	return syscall(SYS_read, fd, b, n);
}
"""


def manifest(version="0.1.2", tag=None, body=EFI, **over):
    f = {"version": version, "tag": tag or "v" + version, "commit": "0123456789" * 4,
         "file": f"arielos-{version}.efi", "size": len(body), "sha256": hashlib.sha256(body).hexdigest(),
         "data-version": 1, "min-version": "0.1.0"}
    f.update({k.replace("_", "-"): v for k, v in over.items()})
    return ("arielos-update 1\n" + "".join(f"{k} {v}\n" for k, v in f.items())).encode()


class Server:
    """An HTTPS server (cert None: plain HTTP). pages: path -> bytes, (status, headers, body) or a
    function of the handler. `seen` holds each request's path and headers."""

    def __init__(self, certs, pages, cert="good"):
        self.pages, self.seen, self.stop = pages, [], threading.Event()
        outer = self

        class Handler(http.server.BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"
            timeout = 30
            server_stop = outer.stop            # set at the case's end, for the pages that hold a line open

            def do_GET(self):
                outer.seen.append((self.path, dict(self.headers)))
                page = outer.pages.get(self.path, (404, {}, b"no such page\n"))
                if callable(page):
                    self.close_connection = True
                    return page(self)
                status, headers, body = page if isinstance(page, tuple) else (200, {}, page)
                self.answer(status, headers, len(body))
                self.wfile.write(body)

            def answer(self, status, headers, length):
                self.send_response(status)
                for k, v in headers.items():
                    self.send_header(k, v)
                if length is not None:
                    self.send_header("Content-Length", str(length))
                self.end_headers()

            def log_message(self, *a):
                pass

        class Http(http.server.ThreadingHTTPServer):
            daemon_threads = True

            def handle_error(self, *a):         # a refused handshake or a closed line is a case's subject
                pass

        self.http = Http(("127.0.0.1", 0), Handler)
        self.port = self.http.server_address[1]
        self.url = f"{'https' if cert else 'http'}://localhost:{self.port}"
        if cert:
            ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            ctx.load_cert_chain(os.path.join(certs, cert + ".pem"))
            self.http.socket = ctx.wrap_socket(self.http.socket, server_side=True, do_handshake_on_connect=False)
        threading.Thread(target=self.http.serve_forever, kwargs={"poll_interval": 0.05}, daemon=True).start()

    def close(self):
        self.stop.set()
        self.http.shutdown()
        self.http.server_close()


class Run:
    """One case's folder, servers and helper runs. The first wrong thing raises AssertionError."""

    def __init__(self, helper, certs, tmp):
        self.helper, self.certs, self.tmp, self.servers = helper, certs, tmp, []
        self.dir = os.path.join(tmp, "update")
        self.drives = None                      # the folder of the USB drives, once there is one
        self.version("0.1.1")

    def version(self, text):
        with open(os.path.join(self.tmp, "version"), "w") as f:
            f.write(text + "\n")

    def server(self, pages, cert="good"):
        s = Server(self.certs, pages, cert)
        self.servers.append(s)
        return s

    def release(self, body=EFI, page=None, text=None, cert="good", **over):
        """a server with one release, 0.1.2 when over does not say; page: the system file's answer"""
        text = text if text is not None else manifest(body=body, **over)
        f = dict(l.split(" ", 1) for l in text.decode("latin-1").splitlines() if " " in l)
        where = f"/download/{f.get('tag')}/"
        return self.server({LATEST: text, where + "arielos-update.txt": text,
                            where + f.get("file", "-"): body if page is None else page}, cert)

    def args(self, op, base, *more):
        return [self.helper, "--base", base, "--ca", os.path.join(self.certs, "ca.pem"), "--version-file",
                os.path.join(self.tmp, "version"), "--dir", self.dir, *more, op]

    def run(self, op, server, *more, env=None, under=()):
        """under: a command that runs the helper"""
        base = server if isinstance(server, str) else server.url
        t = time.monotonic()
        p = subprocess.run([*under, *self.args(op, base, *more)], capture_output=True, text=True, timeout=25, env=env)
        self.took = time.monotonic() - t
        assert not p.stderr, "stderr: " + p.stderr
        return self.judge(p.stdout, p.returncode, op)

    def judge(self, out, code, op):
        lines = self.lines = out.splitlines()
        assert lines and re.fullmatch(rf"ariel-system-update 1 ({op}|-) (\S+)", lines[0]), "first line: " + out
        kinds = r"state (checking|downloading|installing)|drive [0-7]|update \S+ \d+|progress \d+ \d+"
        assert all(re.fullmatch(kinds, l) for l in lines[1:-1]), "a line that is not the protocol's: " + out
        assert lines[-1].startswith("end ") and out.endswith("\n"), "no end line: " + out
        status = lines[-1].split()[1]
        assert status in STATUS, "an unknown status: " + lines[-1]
        want = 2 if status == "usage" else 0 if status == "ready" or \
            (op == "check" and status in STATUS[:4]) or (op == "install" and status in ("installed", "none")) else 1
        assert code == want, f"exit {code} with {lines[-1]}"
        drive = [i for i, l in enumerate(lines) if l.startswith("drive ")]
        assert drive in ([], [2]) and (not drive or (self.drives and lines[1] == "state checking")), "the drive line: " + out
        self.drive = int(lines[2][6:]) if drive else None
        return lines[-1][4:]

    def want(self, got, *starts):
        assert any(got == s or got.startswith(s + " ") for s in starts), f"got '{got}', not {' or '.join(starts)}"
        return got

    def empty(self):
        left = os.listdir(self.dir) if os.path.isdir(self.dir) else []
        assert not left, f"left in the folder: {left}"

    def usb(self, n, files, folder="ARIEL/UPDATE"):
        """drive n, made again, with these files (None: a FIFO; a str: a link there) in that folder"""
        self.drives = os.path.join(self.tmp, "mnt")
        shutil.rmtree(os.path.join(self.drives, f"usb{n}"), ignore_errors=True)
        at = os.path.join(self.drives, f"usb{n}", folder)
        os.makedirs(at)
        for name, what in files.items():
            path = os.path.join(at, name)
            if what is None:
                os.mkfifo(path)
            elif isinstance(what, str):
                os.symlink(what, path)
            else:
                with open(path, "wb") as f:
                    f.write(what)
        return at

    def usb_args(self, op, *more):
        return [self.helper, "--source", "usb", "--drives", self.drives, "--version-file",
                os.path.join(self.tmp, "version"), "--dir", self.dir, *more, op]

    def usb_env(self, read=None):
        self.log = os.path.join(self.tmp, "shim.log")
        open(self.log, "w").close()
        return {**os.environ, "LD_PRELOAD": os.path.join(self.certs, "shim.so"), "SHIM_LOG": self.log,
                **({"SHIM_READ": read} if read else {})}

    def tree(self):
        """all of the drives: names, kinds, permissions, times and bytes"""
        got = {}
        for d, dirs, files in os.walk(self.drives):
            for path in [d, *(os.path.join(d, n) for n in dirs + files)]:
                s = os.lstat(path)
                got[path] = (s.st_ino, s.st_mode, s.st_size, s.st_mtime_ns, s.st_ctime_ns,
                             open(path, "rb").read() if stat.S_ISREG(s.st_mode) else None)
        return got

    def from_usb(self, op, drive, *starts, read=None):
        """a run on the drives: its end, and the slot it must name (None: none); a refused download leaves nothing"""
        before = self.tree()
        p = subprocess.run(self.usb_args(op), capture_output=True, text=True, timeout=25, env=self.usb_env(read))
        assert p.returncode >= 0, f"ended by signal {-p.returncode}" + (": it made a socket" if p.returncode == -signal.SIGSYS else "")
        assert not p.stderr, "stderr: " + p.stderr
        got = self.want(self.judge(p.stdout, p.returncode, op), *starts)
        assert self.drive == drive, f"it named drive {self.drive}, not {drive}: {got}"
        assert self.tree() == before, "the drives were changed"
        if op == "download" and not got.startswith("ready "):
            self.empty()
        return got

    def both(self, drive, *starts, read=None):
        for op in ("check", "download"):
            self.from_usb(op, drive, *starts, read=read)

    def refused(self, server, *starts, more=()):
        """a download that must end so and leave nothing"""
        got = self.want(self.run("download", server, *more), *starts)
        self.empty()
        return got


# ---------------------------------------------------------------- the cases

def c_versions(r):
    s = r.release()
    for ours, want in (("0.1.1", f"update 0.1.2 {len(EFI)}"), ("0.1.2-dev", f"update 0.1.2 {len(EFI)}"),
                       ("0.1.2", "none 0.1.2"), ("0.1.3-dev", "none 0.1.2"), ("0.1.10", "none 0.1.2")):
        r.version(ours)
        got = r.run("check", s)
        assert got == want, f"{ours}: got '{got}', not '{want}'"
    r.refused(s, "none 0.1.2")
    assert all(p == LATEST for p, _ in s.seen), "the file was asked for without an update"


def c_not_for_us(r):
    s = r.release(version="0.3.0", min_version="0.2.0")
    assert r.run("check", s) == "min-version 0.3.0 0.2.0"
    r.refused(s, "min-version")
    s = r.release(version="0.3.0", data_version=2)
    assert r.run("check", s) == "data-version 0.3.0 2"
    r.refused(s, "data-version")


def c_download(r):
    """GitHub's form: the latest link leads to the tag's, that one to another host; what an earlier
    download left is removed first, another file is not; the requests carry nothing of the console."""
    text = manifest()
    store = r.server({"/blob/m": text, "/blob/f": EFI})
    s = r.server({LATEST: (302, {"Location": "/download/v0.1.2/arielos-update.txt"}, b""),
                  "/download/v0.1.2/arielos-update.txt": (302, {"Location": store.url + "/blob/m"}, b"moved"),
                  "/download/v0.1.2/arielos-0.1.2.efi": (302, {"Location": store.url + "/blob/f"}, b"moved")})
    os.mkdir(r.dir, 0o700)
    for n in ("arielos-0.1.1.efi", "arielos-0.1.2.efi.part", "arielos-update.txt", "mine.txt"):
        open(os.path.join(r.dir, n), "w").close()
    path = os.path.join(r.dir, "arielos-0.1.2.efi")
    assert r.run("download", s) == f"ready 0.1.2 {len(EFI)} {path}"
    assert sorted(os.listdir(r.dir)) == ["arielos-0.1.2.efi", "arielos-update.txt", "mine.txt"], os.listdir(r.dir)
    with open(os.path.join(r.dir, "arielos-update.txt"), "rb") as f:
        assert f.read() == text, "the manifest beside it is not the one published"
    with open(path, "rb") as f:
        assert f.read() == EFI, "the file is not the one published"
    p = [l for l in r.lines if l.startswith("progress ")]
    assert p[0] == f"progress 0 {len(EFI)}" and p[-1] == f"progress {len(EFI)} {len(EFI)}", p
    for _, h in s.seen + store.seen:
        assert set(h) == {"Host", "User-Agent", "Accept"} and h["User-Agent"] == "ArielOS", f"headers {h}"


def c_to_http(r):
    plain = r.server({"/f": EFI, "/m": manifest()}, cert=None)
    r.refused(r.release(page=(302, {"Location": plain.url + "/f"}, b"")), "redirect")
    s = r.server({LATEST: (302, {"Location": plain.url + "/m"}, b"")})
    r.want(r.run("check", s), "redirect")
    assert not plain.seen, "the plain http server was asked"


def c_loop(r):
    s = r.server({LATEST: (302, {"Location": LATEST}, b"")})
    r.want(r.run("check", s), "redirect")
    assert len(s.seen) == 6, f"{len(s.seen)} requests"


def sends(body, length, whole_end):
    """an answer with that Content-Length (None: none, the end is the connection's), then body; whole_end:
    the line is closed as TLS asks (close_notify), else cut"""
    def page(h):
        h.answer(200, {"Connection": "close"}, length)
        h.wfile.write(body)
        h.wfile.flush()
        if whole_end:
            h.connection.unwrap()
        else:
            socket.socket.shutdown(h.connection, socket.SHUT_RDWR)
    return page


def c_cut(r):
    r.refused(r.release(page=sends(EFI[:200_000], len(EFI), False)), "server")
    r.refused(r.release(page=sends(EFI[:200_000], None, True)), "size")


def endless(h):
    h.answer(200, {"Connection": "close"}, None)
    h.wfile.write(EFI)
    while not h.server_stop.wait(0.05):
        h.wfile.write(b"x" * 10_000)
        h.wfile.flush()


def c_long(r):
    r.refused(r.release(page=EFI + b"x"), "size")
    s = r.release(page=endless)                 # stopped at the size: it does not wait for an end that never comes
    r.refused(s, "size")
    assert r.took < 10, f"{r.took:.1f} s"


def c_hash(r):
    r.refused(r.release(page=EFI[:-1] + bytes([EFI[-1] ^ 1])), "hash")


def c_not_efi(r):
    r.refused(r.release(body=b"ZM" + EFI[2:]), "not-efi")


def c_stranger(r):
    s = r.release(cert="stranger")
    r.want(r.run("check", s), "certificate")
    r.refused(s, "certificate")
    assert not s.seen, "a request was sent to a server that was not trusted"
    # the redirect's server is checked as the first one is
    bad = r.server({"/f": EFI}, cert="stranger")
    r.refused(r.release(page=(302, {"Location": bad.url + "/f"}, b"")), "certificate")
    assert not bad.seen, "a request was sent to a redirect's server that was not trusted"


def c_host(r):
    s = r.release(cert="host")
    r.want(r.run("check", s), "certificate")
    assert not s.seen


def c_no_ca(r):
    r.want(r.run("check", r.release(), "--ca", os.path.join(r.tmp, "none.pem")), "certificate")


def c_clock(r):
    got = r.want(r.run("check", r.release(cert="expired")), "clock")
    assert "expired" in got and time.strftime("%Y-%m-%d", time.gmtime()) in got, got
    got = r.want(r.run("check", r.release(cert="early")), "clock")
    assert "not valid yet" in got, got


def c_http(r):
    r.want(r.run("check", r.server({})), "http 404 arielos-update.txt")
    r.want(r.run("check", r.server({LATEST: (503, {}, manifest())})), "http 503")
    r.want(r.run("check", r.server({LATEST: (203, {}, manifest())})), "http 203")
    r.want(r.run("check", r.server({LATEST: (203, {}, b"x" * 9000)})), "http 203")
    r.want(r.run("check", r.server({LATEST: (204, {}, b"")})), "http 204")
    r.refused(r.release(page=(404, {}, EFI)), "http 404 arielos-0.1.2.efi")


def c_refused(r):
    with socket.socket() as s:                  # bound, never listening: nobody else takes the port
        s.bind(("127.0.0.1", 0))
        r.want(r.run("check", f"https://localhost:{s.getsockname()[1]}"), "server")


def c_silent(r):
    """accepted by the kernel, then nothing: the connect limit ends it, not the stall limit"""
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        s.listen()
        r.want(r.run("check", f"https://localhost:{s.getsockname()[1]}", "--connect-limit", "2"), "server no connection")
    assert 1.5 < r.took < 8, f"{r.took:.1f} s"


def c_stall(r):
    """silent after the request, then silent in the middle of the file: the stall limit"""
    r.want(r.run("check", r.server({LATEST: lambda h: h.server_stop.wait(40)}), "--stall-limit", "2"), "server it stopped")
    assert 1.5 < r.took < 10, f"{r.took:.1f} s"

    def half(h):
        h.answer(200, {}, len(EFI))
        h.wfile.write(EFI[:200_000])
        h.wfile.flush()
        h.server_stop.wait(40)
    r.refused(r.release(page=half), "server it stopped", more=("--stall-limit", "2"))
    assert 1.5 < r.took < 10, f"{r.took:.1f} s"


def endless_redirect(to, chunked):
    """a redirect whose body never ends, too fast for the stall limit"""
    def page(h):
        h.answer(302, {"Location": to, **({"Transfer-Encoding": "chunked"} if chunked else {})},
                 None if chunked else 99999999999999)
        while not h.server_stop.wait(0.05):
            h.wfile.write(b"2710\r\n" + b"x" * 10_000 + b"\r\n" if chunked else b"x" * 10_000)
            h.wfile.flush()
    return page


def c_endless_redirect(r):
    """by its length; then in chunks, at the second hop; then the manifest's"""
    limits = ("--connect-limit", "2", "--stall-limit", "2")
    late = "server arielos-0.1.2.efi did not begin within 4 seconds"
    r.refused(r.release(page=endless_redirect("/f", False)), late, more=limits)
    assert 3.5 < r.took < 10, f"{r.took:.1f} s"
    second = r.server({"/f": endless_redirect("/g", True)})
    r.refused(r.release(page=(302, {"Location": second.url + "/f"}, b"moved")), late, more=limits)
    assert second.seen and r.took < 10, f"{r.took:.1f} s"
    r.want(r.run("check", r.server({LATEST: endless_redirect("/m", False)}), *limits), "server arielos-update.txt did not begin")


def slow_headers(to=None):
    """header lines without end, or a redirect whose headers take 1.5 s"""
    def page(h):
        h.send_response(302 if to else 200)
        h.flush_headers()
        end = time.monotonic() + (1.5 if to else 60)
        while time.monotonic() < end and not h.server_stop.wait(0.05):
            h.wfile.write(b"X-More: " + b"x" * 100 + b"\r\n")
            h.wfile.flush()
        if to:
            h.wfile.write(f"Location: {to}\r\nContent-Length: 0\r\n\r\n".encode())
    return page


def c_slow_headers(r):
    """libcurl does not count header bytes as movement: the stall limit ends them. It starts again at each hop;
    the limit on the first byte does not, and ends the third hop here before the stall limit would (3 + 2 s)"""
    limits = ("--connect-limit", "2", "--stall-limit", "2")
    r.refused(r.release(page=slow_headers()), "server it stopped answering after 0 bytes", more=limits)
    assert 1.5 < r.took < 10, f"{r.took:.1f} s"
    s = r.release(page=slow_headers("/a"))
    s.pages.update({"/a": slow_headers("/b"), "/b": slow_headers()})
    r.refused(s, "server arielos-0.1.2.efi did not begin within 4 seconds", more=limits)
    assert s.seen[-1][0] == "/b" and 3.5 < r.took < 10, f"{r.took:.1f} s, {s.seen}"


def c_slow(r):
    """a file that moves is taken whole, though it takes longer than its first byte may"""
    def page(h):
        h.answer(200, {}, len(EFI))
        for i in range(0, len(EFI), 30_000):
            h.wfile.write(EFI[i:i + 30_000])
            h.wfile.flush()
            h.server_stop.wait(0.8)
    r.want(r.run("download", r.release(page=page), "--connect-limit", "3", "--stall-limit", "2"), "ready")
    assert r.took > 6, f"{r.took:.1f} s: not past the limit, 5 s"


# In a network namespace of its own: a route that says 192.0.2.1 (TEST-NET-1, RFC 5737) is unreachable, then the
# helper. SIOCADDRT (linux/sockios.h) with struct rtentry and RTF_UP | RTF_HOST | RTF_REJECT (linux/route.h).
NO_WAY = """
import fcntl, os, socket, struct, sys
to = struct.pack("=H2x4s8x", socket.AF_INET, socket.inet_aton("192.0.2.1"))
fcntl.ioctl(socket.socket(socket.AF_INET, socket.SOCK_DGRAM), 0x890B,
            struct.pack("L16s16s16sHhLPhPLLH6x", 0, to, bytes(16), bytes(16), 0x205, 0, 0, 0, 0, 0, 0, 0, 0))
os.execv(sys.argv[1], sys.argv[1:])
"""


def c_unreachable(r):
    """no way to the host (EHOSTUNREACH), then none to its network (ENETUNREACH)"""
    alone = ("unshare", "-Urn")
    if not shutil.which("unshare") or subprocess.run([*alone, "true"], capture_output=True).returncode:
        return "not run: no network namespace can be made here"
    under = (*alone, sys.executable, "-I", "-c", NO_WAY)
    r.want(r.run("check", "https://192.0.2.1", under=under), "network " + os.strerror(errno.EHOSTUNREACH))
    r.want(r.run("check", "https://192.0.2.2", under=under), "network " + os.strerror(errno.ENETUNREACH))


def c_earlier(r):
    """a download that ends before it asks anything leaves no earlier file either"""
    os.mkdir(r.dir, 0o700)
    open(os.path.join(r.dir, "arielos-0.1.1.efi"), "w").close()
    r.version("one")
    s = r.release()
    r.refused(s, "version")
    assert not s.seen


def c_manifest(r):
    good = manifest()
    for text in (b"", good.replace(b"\n", b"\r\n"), good[:-1], b"<html>\n", good.replace(b"update 1", b"update 2"),
                 good.replace(b"size ", b"size 0"), good + b"x" * 3000 + b" y\n" + b"z" * 1000 + b" y\n"):
        r.want(r.run("check", r.server({LATEST: text})), "manifest")
    r.refused(r.release(text=good[:-1]), "manifest")
    r.want(r.run("check", r.server({LATEST: good + b"note " + b"x" * (4096 - len(good) - 6) + b"\n"})), "update")


def c_tag(r):
    daily = manifest("0.1.2-dev", "daily-2026-12-25")
    at = "/download/daily-2026-12-25/"
    s = r.server({LATEST: manifest("0.1.1"), at + "arielos-update.txt": daily, at + "arielos-0.1.2-dev.efi": EFI})
    r.want(r.run("check", s), "none 0.1.1")
    r.want(r.run("download", s, "--tag", "daily-2026-12-25"), "ready 0.1.2-dev")
    s = r.server({"/download/v0.1.3/arielos-update.txt": manifest()})
    r.want(r.run("check", s, "--tag", "v0.1.3"), "manifest it is of v0.1.2, not of")


def c_room(r):
    """a tmpfs smaller than the file: /dev/shm; nothing is asked for past the manifest"""
    if shutil.disk_usage("/dev/shm").free >= 2147483647:
        return "not run: /dev/shm has 2 GiB free"
    r.dir = tempfile.mkdtemp(prefix="ariel-update-", dir="/dev/shm")
    try:
        s = r.release(size=2147483647)
        r.refused(s, "room 2147483647")
        assert len(s.seen) == 1, s.seen
        r.want(r.run("download", r.release()), "ready")
    finally:
        shutil.rmtree(r.dir)


def slow(h):
    h.answer(200, {}, len(EFI))
    for i in range(0, len(EFI), 10_000):
        h.wfile.write(EFI[i:i + 10_000])
        h.wfile.flush()
        if h.server_stop.wait(0.5):
            return


def started(r, args, env=None):
    p = subprocess.Popen(args, stdout=subprocess.PIPE, text=True, env=env)
    out = ""
    while "progress 1" not in out:              # some bytes are in: 10000 or more
        l = p.stdout.readline()
        assert l, "it ended before the file came: " + out
        out += l
    assert os.listdir(r.dir) == ["arielos-0.1.2.efi.part"], os.listdir(r.dir)
    return p, out


def cancelled(r, args, env=None):
    for sig in (signal.SIGTERM, signal.SIGQUIT):
        p, out = started(r, args, env)
        p.send_signal(sig)
        r.want(r.judge(out + p.communicate(timeout=10)[0], p.returncode, "download"), "cancelled")
        done = int([l for l in r.lines if l.startswith("progress ")][-1].split()[1])
        assert done < len(EFI) // 2, f"heard only after {done} bytes"
        r.empty()
    p, out = started(r, args, env)              # the launcher gone: its end of the pipe closed
    p.stdout.close()
    assert p.wait(timeout=10) == 1
    r.empty()


def c_cancel(r):
    cancelled(r, r.args("download", r.release(page=slow).url))


def c_busy(r):
    os.mkdir(r.dir, 0o700)
    fd = os.open(r.dir, os.O_RDONLY)
    s = r.release()
    try:
        fcntl.flock(fd, fcntl.LOCK_EX)
        r.want(r.run("download", s), "busy")
        r.want(r.run("check", s), "update")
        assert len(s.seen) == 1
    finally:
        os.close(fd)
    r.want(r.run("download", s), "ready")


def c_folder(r):
    os.mkdir(os.path.join(r.tmp, "else"))
    os.symlink("else", r.dir)
    r.want(r.run("download", r.release()), "io open")
    os.unlink(r.dir)
    os.mkdir(r.dir)
    os.chmod(r.dir, 0o777)
    r.want(r.run("download", r.release()), "io")


def c_environment(r):
    """what libcurl and OpenSSL read from the environment changes nothing"""
    keys = os.path.join(r.tmp, "keys")
    env = {**os.environ, "SSLKEYLOGFILE": keys, "https_proxy": "http://127.0.0.1:1", "ALL_PROXY": "http://127.0.0.1:1",
           "SSL_CERT_FILE": "/none", "OPENSSL_CONF": "/none", "HOME": r.tmp, "CURL_CA_BUNDLE": "/none"}
    r.want(r.run("check", r.release(), env=env), "update")
    assert not os.path.exists(keys), "the session's keys were written to SSLKEYLOGFILE"


def c_name(r):
    addressed = any(l.split(":")[0].strip() != "lo" for l in open("/proc/net/dev").readlines()[2:]) and \
        len(open("/proc/net/route").readlines()) > 1
    r.want(r.run("check", "https://ariel-update.invalid", "--connect-limit", "10"), "resolve" if addressed else "network")
    return "resolve (this machine has a network)" if addressed else "network (this machine has none)"


def c_usage(r):
    s = r.release()
    r.want(r.run("check", s.url.replace("https", "http")), "usage")
    for more in (("--tag", "../x"), ("--tag", "latest"), ("--insecure",), ("--stall-limit", "0"), ("check",)):
        r.want(r.run("check", s, *more), "usage")
    r.want(r.run("instal", s), "usage")
    assert not s.seen
    r.version("one")
    r.want(r.run("check", s), "version")
    os.unlink(os.path.join(r.tmp, "version"))
    r.want(r.run("check", s), "version")


def c_behind(r):
    """a reader that stops reading (the launcher, while a title plays) does not hold the download"""
    def page(h):
        h.answer(200, {}, len(EFI))
        for i in range(0, len(EFI), 10_000):
            h.wfile.write(EFI[i:i + 10_000])
            h.wfile.flush()
            h.server_stop.wait(0.12)
    behind(r, r.args("download", r.release(page=page).url))


def behind(r, args, env=None):
    rd, wr = os.pipe()
    p = subprocess.Popen(args, stdout=wr, env=env)
    out = b""
    while b"progress 1" not in out:
        out += os.read(rd, 4096)
    os.set_blocking(wr, False)
    fill = 0
    try:
        while True:
            fill += os.write(wr, b"#" * 4096)
    except BlockingIOError:
        pass
    os.set_blocking(wr, True)                   # one flag for the helper too: it is its stdout
    os.close(wr)
    part, end = os.path.join(r.dir, "arielos-0.1.2.efi.part"), time.monotonic() + 15
    while os.path.getsize(part) < len(EFI):
        assert time.monotonic() < end, f"held at {os.path.getsize(part)} bytes"
        time.sleep(0.05)
    while b := os.read(rd, 65536):
        out += b
    os.close(rd)
    assert out.count(b"#") == fill
    r.want(r.judge(out.replace(b"#", b"").decode(), p.wait(timeout=10), "download"), "ready")


# ---------------------------------------------------------------- install

NOWHERE = "https://127.0.0.1:1"         # install asks nobody: every case gives it this


class Installer:
    """The stand-in for ariel-update: it writes its arguments to `ran`, does `script` (sh) and ends."""

    def __init__(self, r, script):
        self.path, self.ran = os.path.join(r.tmp, "ariel-update"), os.path.join(r.tmp, "ran")
        with open(self.path, "w") as f:
            f.write(f'#!/bin/sh\ncd {r.tmp}\necho "$#|$1|$2" > ran\necho "ARIEL-UPDATE: some other line"\n{script}\n')
        os.chmod(self.path, 0o755)

    def took(self):
        """what it was given, once; None: it was not run"""
        if not os.path.exists(self.ran):
            return None
        with open(self.ran) as f:
            text = f.read().strip()
        os.unlink(self.ran)
        return text


def says(word, code=0):
    return f'echo "ARIEL-UPDATE: {word}"\nexit {code}'


DONE = says("done: arielos-0.1.2-0123456789ab is installed, 300002 bytes; it starts at the next boot, 3 times at most")


def downloaded(r, **over):
    r.want(r.run("download", r.release(**over)), "ready")


def put(r, i, *starts):
    return r.want(r.run("install", NOWHERE, "--update-program", i.path if isinstance(i, Installer) else i), *starts)


def c_install(r):
    """the file and the SHA-256 of the manifest given to ariel-update; its files removed after it"""
    downloaded(r)
    i = Installer(r, DONE)
    assert put(r, i, "installed") == "installed 0.1.2"
    assert r.lines[1:-1] == ["state installing"], r.lines
    assert i.took() == f"2|{r.dir}/arielos-0.1.2.efi|{hashlib.sha256(EFI).hexdigest()}"
    r.empty()
    put(r, i, "no-file")                        # nothing to install twice
    assert i.took() is None


def c_install_answers(r):
    """each of ariel-update's words, and ends that are none of them; what it did not install stays"""
    downloaded(r)
    both = ["arielos-0.1.2.efi", "arielos-update.txt"]
    refused = "the running system x is not marked good yet"
    assert put(r, Installer(r, says("refused: " + refused, 1)), "refused") == "refused " + refused
    for script in (says("done: x", 1), says("refused: x", 0), "exit 0", "exit 3", "kill -9 $$"):
        assert put(r, Installer(r, script), "io").endswith("last line: ARIEL-UPDATE: " + (
            "done: x" if "done" in script else "refused: x" if "refused" in script else "some other line"))
        assert sorted(os.listdir(r.dir)) == both, os.listdir(r.dir)
    assert put(r, "/none/ariel-update", "io").startswith("io /none/ariel-update: ")
    assert len(r.lines) == 2, "installing was said and nothing ran"
    put(r, Installer(r, says("nothing to do: it is there: it starts at the next boot")), "none 0.1.2 next it is there:")
    r.empty()
    downloaded(r)
    put(r, Installer(r, says("nothing to do: this system is the running one")), "none 0.1.2 running this system")
    r.empty()


def c_install_checked(r):
    """the file and the manifest checked again; what is wrong is never given to ariel-update, and is removed"""
    i, path = Installer(r, DONE), os.path.join(r.dir, "arielos-0.1.2.efi")

    def change(name, text):
        with open(os.path.join(r.dir, name), "wb") as f:
            f.write(text)
    for text, want in ((EFI[:-1] + b"?", "hash"), (EFI[:-1], "size"), (EFI + b"x", "size")):
        downloaded(r)
        change("arielos-0.1.2.efi", text)
        put(r, i, want)
        r.empty()
    downloaded(r)
    change("arielos-0.1.2.efi", b"ZM" + EFI[2:])
    change("arielos-update.txt", manifest(body=b"ZM" + EFI[2:]))
    put(r, i, "not-efi")
    r.empty()
    downloaded(r)
    change("arielos-update.txt", manifest()[:-1])
    put(r, i, "manifest")
    assert os.path.exists(path) and not os.path.exists(os.path.join(r.dir, "arielos-update.txt"))
    downloaded(r)
    change("arielos-update.txt", manifest(data_version=2))
    put(r, i, "data-version 0.1.2 2")
    r.version("0.1.2")
    change("arielos-update.txt", manifest())
    put(r, i, "none 0.1.2 running")
    r.empty()
    assert i.took() is None, "ariel-update was run"


def c_install_no_file(r):
    i = Installer(r, DONE)
    put(r, i, "no-file")
    assert not os.path.exists(r.dir), "the folder was made"
    os.mkdir(r.dir, 0o700)
    put(r, i, "no-file")
    with open(os.path.join(r.dir, "arielos-update.txt"), "wb") as f:
        f.write(manifest())
    put(r, i, "no-file arielos-0.1.2.efi")
    assert i.took() is None


def wait_for(what, why):
    end = time.monotonic() + 10
    while not what():
        assert time.monotonic() < end, why
        time.sleep(0.02)


def begun(r, i):
    """an install, in a process group of its own, whose ariel-update is at work"""
    p = subprocess.Popen(r.args("install", NOWHERE, "--update-program", i.path), stdout=subprocess.PIPE, text=True,
                         start_new_session=True)
    wait_for(lambda: os.path.exists(i.ran), "ariel-update was not run")
    return p


def at_work(r):
    """a stand-in at work until the file "go" is there; it writes "ended" at its end"""
    return Installer(r, "n=0\nwhile [ ! -e go ] && [ $n -lt 200 ]; do sleep 0.05; n=$((n + 1)); done\n"
                        "echo 'ARIEL-UPDATE: writing'\n: > ended\n" + DONE)


def touch(r, name):
    open(os.path.join(r.tmp, name), "w").close()


def c_install_cancel(r):
    """a signal while the file is read again ends it; none does, to the whole group too, once ariel-update works"""
    downloaded(r)
    path = os.path.join(r.dir, "arielos-0.1.2.efi")
    os.unlink(path)
    os.mkfifo(path)                             # a file whose reading waits
    fd = os.open(path, os.O_RDWR)
    os.write(fd, EFI[:1000])
    i = at_work(r)
    p = subprocess.Popen(r.args("install", NOWHERE, "--update-program", i.path), stdout=subprocess.PIPE, text=True)
    wait_for(lambda: struct.unpack("i", fcntl.ioctl(fd, 0x541B, bytes(4)))[0] == 0, "the file was not read")   # FIONREAD
    p.send_signal(signal.SIGTERM)
    r.want(r.judge(p.communicate(timeout=10)[0], p.returncode, "install"), "cancelled")
    assert i.took() is None and os.path.exists(path), "the file was not kept"
    os.close(fd)
    downloaded(r)
    p = begun(r, i)
    for sig in (signal.SIGTERM, signal.SIGINT, signal.SIGHUP, signal.SIGQUIT):
        os.killpg(p.pid, sig)
        time.sleep(0.1)
    assert p.poll() is None, "a signal ended it"
    touch(r, "go")
    r.want(r.judge(p.communicate(timeout=10)[0], p.returncode, "install"), "installed")


def c_install_alone(r):
    """the launcher gone, then this program killed: ariel-update still ends, and the folder is held until then"""
    downloaded(r)
    i = at_work(r)
    p = begun(r, i)
    p.stdout.close()
    touch(r, "go")
    assert p.wait(timeout=10) == 0
    r.empty()
    for n in ("go", "ended", "ran"):
        os.unlink(os.path.join(r.tmp, n))
    downloaded(r)
    p = begun(r, i)
    p.kill()
    p.communicate(timeout=10)
    s = r.release()
    r.want(r.run("download", s), "busy")
    put(r, i, "busy")
    touch(r, "go")
    wait_for(lambda: os.path.exists(os.path.join(r.tmp, "ended")), "ariel-update was cut")
    time.sleep(0.3)
    r.want(r.run("download", s), "ready")


def c_install_real(r):
    """the overlay's own ariel-update, on a folder in place of the boot partition: its three words as they are"""
    def system(seed):
        return b"MZ" + seed * 512 + b"HdrS" + seed * 262_144
    old, new = system(b"A"), system(b"B")
    root, esp = os.path.join(r.tmp, "root"), os.path.join(r.tmp, "esp")
    name = "0.1.1-" + hashlib.sha256(old).hexdigest()[:12]
    shutil.copytree(os.path.join(OVERLAY, "usr/lib/arielos"), os.path.join(root, "usr/lib/arielos"))
    for d in ("run/ariel", "etc", "proc"):
        os.makedirs(os.path.join(root, d))
    for d in ("EFI/BOOT", "ARIEL/SYSTEM", "loader/entries"):
        os.makedirs(os.path.join(esp, d))
    entry = os.path.join(esp, f"loader/entries/arielos-{name}.conf")
    for path, text in ((f"{root}/proc/cmdline", f"ariel.system={name}\n".encode()), (f"{root}/etc/arielos-version", b"0.1.1\n"),
                       (f"{esp}/EFI/BOOT/BOOTX64.EFI", b"MZ a loader"), (f"{esp}/ARIEL/SYSTEM/{name}.efi", old),
                       (entry, f"title ArielOS 0.1.1\nsort-key arielos\nversion 5\nefi /ARIEL/SYSTEM/{name}.efi\n"
                               f"options ariel.system={name}\n".encode())):
        with open(path, "wb") as f:
            f.write(text)
    i = Installer(r, f'ARIEL_UPDATE_ESP={esp} ARIEL_SYSTEM_ROOT={root} exec sh {OVERLAY}/usr/bin/ariel-update "$@"')
    downloaded(r, body=new)
    os.rename(entry, entry.replace(".conf", "+2-1.conf"))      # still on trial
    put(r, i, f"refused the running system {name} is not marked good yet")
    os.rename(entry.replace(".conf", "+2-1.conf"), entry)
    put(r, i, "installed 0.1.2")
    with open(f"{esp}/ARIEL/SYSTEM/0.1.2-{hashlib.sha256(new).hexdigest()[:12]}.efi", "rb") as f:
        assert f.read() == new, "not the file published"
    downloaded(r, body=new)
    put(r, i, "none 0.1.2 next")
    r.empty()


# ---------------------------------------------------------------- the USB drives

F, M = "arielos-0.1.2.efi", "arielos-update.txt"


def release(version="0.1.2", body=EFI, **over):
    """the two files of a release, as they lie on a drive"""
    return {f"arielos-{version}.efi": body, M: manifest(version, body=body, **over)}


def c_usb_versions(r):
    r.usb(2, release())
    for ours, want in (("0.1.1", f"update 0.1.2 {len(EFI)}"), ("0.1.2", "none 0.1.2"), ("0.1.10", "none 0.1.2")):
        r.version(ours)
        assert r.from_usb("check", 2, want) == want
    r.from_usb("download", 2, "none 0.1.2")
    r.version("0.1.1")
    r.usb(2, release("0.3.0", min_version="0.2.0"))
    r.both(2, "min-version 0.3.0 0.2.0")
    r.usb(2, release("0.3.0", data_version=2))
    r.both(2, "data-version 0.3.0 2")


def c_usb_download(r):
    """the copy, its lines, an earlier file removed; then the drive pulled out: the install does not need it"""
    files = release()
    r.usb(7, files)                             # the last slot, ARIEL-GAMES's
    os.mkdir(r.dir, 0o700)
    open(os.path.join(r.dir, "arielos-0.1.1.efi"), "w").close()
    r.from_usb("download", 7, f"ready 0.1.2 {len(EFI)} {r.dir}/{F}")
    assert r.lines[3:6] == [f"update 0.1.2 {len(EFI)}", "state downloading", f"progress 0 {len(EFI)}"], r.lines
    assert r.lines[-2] == f"progress {len(EFI)} {len(EFI)}", r.lines
    assert {n: open(os.path.join(r.dir, n), "rb").read() for n in os.listdir(r.dir)} == files, "not the drive's two files"
    shutil.rmtree(r.drives)
    i = Installer(r, DONE)
    put(r, i, "installed 0.1.2")
    assert i.took() == f"2|{r.dir}/{F}|{hashlib.sha256(EFI).hexdigest()}"


def c_usb_nothing(r):
    r.usb(0, {}, folder="")
    r.both(None, "no-update")
    r.usb(1, {"readme.txt": b"x", "arielos-notes.txt": b"x"})
    r.usb(3, release(), folder="ARIEL")
    r.usb(4, {"ARIEL": b"a file"}, folder="")
    r.both(None, "no-update")
    shutil.rmtree(r.drives)
    r.both(None, "no-update")


def c_usb_one_file(r):
    files = release()
    r.usb(1, {F: files[F]})
    r.both(1, "no-manifest " + F)
    r.usb(1, {M: files[M]})
    r.both(1, "no-system " + F)


def c_usb_bad_file(r):
    """the size is seen by check too; what needs the bytes, by download"""
    for body in (EFI[:-1], EFI + b"x", b""):
        r.usb(1, {**release(), F: body})
        r.both(1, f"size {F} has {len(body)} bytes, the manifest states {len(EFI)}")
    r.usb(1, {**release(), F: EFI[:-1] + bytes([EFI[-1] ^ 1])})
    r.from_usb("check", 1, "update")
    r.from_usb("download", 1, "hash")
    r.usb(1, release(body=b"ZM" + EFI[2:]))
    r.from_usb("download", 1, "not-efi")


def c_usb_manifest(r):
    good = manifest()
    for text, why in ((b"", "its first line"), (good[:-1], "no line feed"), (good + b"note " + b"x" * 4096 + b"\n", "over 4096 bytes")):
        r.usb(1, {F: EFI, M: text})
        r.both(1, "manifest " + why)


def c_usb_several(r):
    """the highest version; the lowest slot of two; with none to take, what is wrong before what is old"""
    r.usb(1, release())
    r.usb(3, release("0.1.10"))
    r.usb(5, release("0.1.9"))
    r.usb(7, release("0.1.10"))
    r.both(3, "update 0.1.10", "ready 0.1.10")
    r.usb(3, {M: b"damaged"})
    r.usb(0, release("0.9.0", min_version="0.2.0"))
    r.both(7, "update 0.1.10", "ready 0.1.10")


def c_usb_order(r):
    """one more drive at a time, each a better answer than all before it"""
    r.usb(7, release("0.1.0"))
    r.both(7, "none 0.1.0")
    r.usb(6, release("0.1.1"))
    r.both(6, "none 0.1.1")
    r.usb(5, {F: EFI})
    r.both(5, "no-manifest")
    r.usb(4, {F: EFI, M: b"damaged"})
    r.both(4, "manifest")
    r.usb(3, {"arielos-update.txt": manifest("0.5.0", data_version=2)})
    r.both(3, "data-version 0.5.0 2")
    r.usb(2, release("0.6.0", min_version="0.2.0"))
    r.both(2, "min-version 0.6.0")
    r.usb(1, release())
    r.both(1, "update 0.1.2", "ready 0.1.2")


def c_usb_chosen_bad(r):
    """the highest version's system file is wrong: refused, though another drive has a good one"""
    r.usb(1, release())
    at = r.usb(3, {**release("0.1.3"), "arielos-0.1.3.efi": EFI[:-1] + b"?"})
    r.from_usb("download", 3, "hash arielos-0.1.3.efi")
    os.unlink(os.path.join(at, "arielos-0.1.3.efi"))
    r.both(3, "no-system arielos-0.1.3.efi")


def c_usb_odd(r):
    """a FIFO, a link and a folder in place of each file; a link in place of the folder"""
    files = release()
    for odd in (None, "../../real", {}):
        for name, want in ((M, "manifest it is not a regular file"), (F, "no-system " + F)):
            at = r.usb(1, {n: b for n, b in files.items() if n != name} | ({} if odd == {} else {name: odd}))
            with open(os.path.join(at, "../../real"), "wb") as f:
                f.write(files[name])
            if odd == {}:
                os.mkdir(os.path.join(at, name))
            r.both(1, want)
    r.usb(1, files, folder="real")
    os.mkdir(os.path.join(r.drives, "usb1/ARIEL"))
    os.symlink("../real", os.path.join(r.drives, "usb1/ARIEL/UPDATE"))
    r.both(None, "no-update")


def c_usb_lost(r):
    """the read fails at the start and in the middle of each file; a drive that fails does not hide a good one"""
    r.usb(1, release())
    r.both(1, "drive-lost " + M, read=M + ":0:0")
    r.both(1, "drive-lost " + M, read=M + ":100:0")
    r.from_usb("download", 1, f"drive-lost {F} was not read after 0 bytes: Input/output error", read=F + ":0:0")
    r.from_usb("download", 1, f"drive-lost {F} was not read after 200000 bytes: Input/output error", read=F + ":200000:0")
    assert "state downloading" in r.lines, r.lines
    r.usb(0, release("0.1.3"))
    gone = f"usb0/ARIEL/UPDATE/{M}:0:0"
    r.from_usb("download", 1, "ready", read=gone)
    r.usb(1, {M: b"damaged"})
    r.both(0, "drive-lost " + M, read=gone)


def c_usb_cancel(r):
    r.usb(1, release())
    cancelled(r, r.usb_args("download"), r.usb_env(F + ":-1:200"))


def c_usb_behind(r):
    r.usb(1, release())
    behind(r, r.usb_args("download"), r.usb_env(F + ":-1:120"))


def c_usb_read_only(r):
    """a drive whose permissions let nothing be written; each open there is a reading one, that follows no link and
    never waits (the flags, since the tests may run as root); the files themselves are compared after every run"""
    r.usb(1, release())
    for d, _, files in os.walk(r.drives, topdown=False):
        for path in [*(os.path.join(d, n) for n in files), d]:
            os.chmod(path, 0o444 if path != d else 0o555)
    try:
        r.from_usb("download", 1, "ready")
    finally:
        for d, _, _ in os.walk(r.drives):
            os.chmod(d, 0o755)
    seen = [l.split(" ", 2) for l in open(r.log).read().splitlines() if f" {r.drives}/" in l]
    assert {p.rsplit("/", 1)[1] for _, _, p in seen} >= {"usb1", "ARIEL", "UPDATE", F, M}, seen
    must = os.O_CLOEXEC | os.O_NOFOLLOW | os.O_NONBLOCK
    for _, flags, path in seen:
        assert int(flags) & ~os.O_DIRECTORY & ~0o100000 == must, f"{path} opened with {int(flags):o}"     # 0100000: O_LARGEFILE


def c_usb_no_network(r):
    """every run above dies at a socket; here libcurl is not started either, and the same shim sees both of the
    network's: without them this case would prove nothing"""
    r.usb(1, release())
    r.both(1, "update", "ready")
    assert "open " in open(r.log).read() and "curl\n" not in open(r.log).read(), "libcurl was started"
    p = subprocess.run(r.args("check", NOWHERE), capture_output=True, timeout=25, env=r.usb_env())
    assert p.returncode == -signal.SIGSYS, f"a socket was not seen: {p.returncode}"
    assert "curl\n" in open(r.log).read(), "libcurl's start was not seen"


def c_usb_usage(r):
    r.usb(1, release())
    env = r.usb_env()

    def usage(*args):
        p = subprocess.run([r.helper, *args], capture_output=True, text=True, timeout=25, env=env)
        r.want(r.judge(p.stdout, p.returncode, "-"), "usage")
        assert r.lines[0] == "ariel-system-update 1 - -"
    for more in (("--tag", "v0.1.2"), ("--base", NOWHERE), ("--ca", "/none"), ("--connect-limit", "5"), ("--stall-limit", "5")):
        usage(*r.usb_args("check", *more)[1:])
    usage(*r.usb_args("install")[1:])
    for source in ("network", ""):
        usage("--source", source, "check")
    usage("--drives", r.drives, "check")
    assert not os.path.exists(r.dir)


CASES = {n[2:]: f for n, f in list(globals().items()) if n.startswith("c_")}

# what is wrong, the case that must see it, the text and what takes its place
MUTANTS = [
    ("any certificate taken", "stranger", "CURLOPT_SSL_VERIFYPEER, 1L", "CURLOPT_SSL_VERIFYPEER, 0L"),
    ("any host name taken", "host", "CURLOPT_SSL_VERIFYHOST, 2L", "CURLOPT_SSL_VERIFYHOST, 0L"),
    ("a redirect to http followed", "to_http", '"https");\n\tSET(CURLOPT_REDIR_PROTOCOLS_STR, "https"',
     '"https,http");\n\tSET(CURLOPT_REDIR_PROTOCOLS_STR, "https,http"'),
    ("the clock not named", "clock", "if (verify == X509_V_ERR_CERT_NOT_YET_VALID ||", "if (0 && verify == X509_V_ERR_CERT_NOT_YET_VALID ||"),
    ("the hash not compared", "hash", "if (strcmp(hex, m->sha256))", "if (0)"),
    ("a short file taken", "cut", "if (g.got != m->size)", "if (0)"),
    ("not stopped at the size", "long", "if (n > g->max - g->got) {", "if (g->mem && n > g->max - g->got) {"),
    ("the MZ not looked for", "not_efi", "if (g.got < 2 || g.head[0] != 'M' || g.head[1] != 'Z')", "if (0)"),
    ("the partial file left", "hash", "unlinkat(g_dir, g_part_name, 0);", ";"),
    ("the room not asked", "room", "need_room(m->size);", ";"),
    ("an earlier file left", "download", "unlinkat(g_dir, n, 0))", "0)"),
    ("another status taken", "http", "if (code != 200)                        /* a page", "if (0)                        /* a page"),
    ("an empty answer's status not read", "http", "if (code != 200)                        /* an empty", "if (0)                        /* an empty"),
    ("the environment kept", "environment", "clearenv();", ";"),
    ("no stall limit", "stall", "SET(CURLOPT_LOW_SPEED_TIME, o_stall);", ";"),
    ("no connect limit", "silent", "SET(CURLOPT_CONNECTTIMEOUT, o_connect);", ";"),
    ("no limit before the first byte", "endless_redirect", "if (!g->got && ms_since(&g->start)", "if (0 && ms_since(&g->start)"),
    ("no stall limit on the headers", "slow_headers", "SET(CURLOPT_LOW_SPEED_TIME, o_stall);", ";"),
    ("no limit on slow headers over the hops", "slow_headers", "if (!g->got && ms_since(&g->start)", "if (0 && ms_since(&g->start)"),
    ("that limit over the whole file", "slow", "if (!g->got && ms_since(&g->start)", "if (ms_since(&g->start)"),
    ("no way to the host not named", "unreachable", "os == EHOSTUNREACH || ", ""),
    ("the folder emptied after the version", "earlier", "if (down)                               /* first", "if (down && known)                      /* first"),
    ("a signal not heard", "cancel", "{ (void)s; g_cancel = 1; }", "{ (void)s; }"),
    ("SIGQUIT not caught", "cancel", "sigaction(SIGQUIT, &sa, NULL);", ";"),
    ("the user agent changed", "download", '"ArielOS");', '"ArielOS/0.1.1");'),
    ("no lock", "busy", "if (flock(g_dir, LOCK_EX | LOCK_NB))", "if (0)"),
    ("a full pipe holds the download", "behind", " && !reader_behind()", ""),
    ("the manifest not kept", "install", "keep_manifest(text, text_n);", ";"),
    ("the file left after the install", "install", "if (k == 0 && code == 0) {\n\t\tforget(m->file);", "if (k == 0 && code == 0) {"),
    ("ariel-update's exit code not read", "install_answers", "if (k == 0 && code == 0) {", "if (k == 0) {"),
    ("a refused file removed", "install_answers", "if (k == 2 && code == 1)", "if (k == 2 && (forget(m->file), code == 1))"),
    ("installed before taken as running", "install_answers", '? "next" : "running"', '? "running" : "running"'),
    ("the file's hash not compared again", "install_checked", "same = !strcmp(m->sha256, hex)", "same = true"),
    ("the file's size not compared again", "install_checked", "whole = got == m->size", "whole = true"),
    ("the MZ not looked for again", "install_checked", "if (whole && same && mz)", "if (whole && same)"),
    ("the manifest not judged again", "install_checked", "\tjudge(m, ours, 1);", "\t;"),
    ("a file that is not newer installed", "install_checked", "if (um_judge(m, ours) == UM_NONE) {", "if (0) {"),
    ("no folder not named", "install_no_file", "if (g_dir < 0 && errno == ENOENT)", "if (0)"),
    ("no manifest not named", "install_no_file", "if (mfd < 0 && errno == ENOENT)", "if (0)"),
    ("a signal not heard while the file is read", "install_cancel", "if (g_cancel)\n\t\t\tEND(1, \"cancelled\");\n\t\tif (r < 0)", "if (r < 0)"),
    ("ariel-update in the launcher's group", "install_cancel", "setsid();", ";"),
    ("a signal ends the wait for ariel-update", "install_cancel", "if (errno != EINTR)\n\t\t\tEND(1, \"io waitpid", "if (1)\n\t\t\tEND(1, \"io waitpid"),
    ("the folder not held by ariel-update", "install_alone", "fcntl(g_dir, F_DUPFD, 100) < 0 || ", ""),
    ("the tag not compared", "tag", "if (o_tag && strcmp(o_tag, m->tag))", "if (0)"),
    ("the last slot not looked at", "usb_download", "#define DRIVES   8", "#define DRIVES   7"),
    ("the lowest version taken", "usb_several", "um_compare(&a.m.v, &best.m.v) > 0", "um_compare(&a.m.v, &best.m.v) < 0"),
    ("a tie to the highest slot", "usb_several", "um_compare(&a.m.v, &best.m.v) > 0", "um_compare(&a.m.v, &best.m.v) >= 0"),
    ("a bad manifest before a good one", "usb_several", "S_BAD, S_LOST, S_NOT_FOR_US, S_UPDATE }", "S_LOST, S_NOT_FOR_US, S_UPDATE, S_BAD }"),
    ("an old file before a damaged one", "usb_order", "S_OLD, S_NO_MANIFEST, S_BAD,", "S_NO_MANIFEST, S_BAD, S_OLD,"),
    ("another drive taken for a missing file", "usb_chosen_bad", "a == UM_UPDATE ? S_UPDATE",
     "a == UM_UPDATE && !faccessat(s->dir, s->m.file, F_OK, 0) ? S_UPDATE"),
    ("the drive not named", "usb_versions", 'line("drive %d", best.n);', ";"),
    ("nothing found not named", "usb_nothing", "if (best.rank == S_NOTHING)", "if (0)"),
    ("the install needs the drive", "usb_download", "\t\trecheck(&m, &ours);",
     '\t\tchar d[PATH_MAX];\n\t\tsnprintf(d, sizeof(d), "%s/../mnt", o_dir);\n\t\tif (!access(d, F_OK))\n\t\t\trecheck(&m, &ours);\n\t\telse\n\t\t\tEND(1, "drive-lost");'),
    ("a file with no manifest not named", "usb_one_file", "\t\t\ts->rank = S_NO_MANIFEST;", "\t\t\t;"),
    ("a missing system file taken as a lost drive", "usb_one_file", "if (fd < 0 && (errno == ENOENT || errno == ELOOP))", "if (0)"),
    ("the size not compared by check", "usb_bad_file", "if ((uint64_t)st.st_size != m->size)", "if (0)"),
    ("a link followed", "usb_odd", "O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK)", "O_CLOEXEC | O_NONBLOCK)"),
    ("anything taken as a file", "usb_odd", "S_ISREG(st->st_mode) ? 0 : ELOOP", "0"),
    ("an open that can wait", "usb_read_only", "O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK)", "O_CLOEXEC | O_NOFOLLOW)"),
    ("a failed read taken as the end", "usb_lost", "g->rerr = errno;", ";"),
    ("a signal not heard during the copy", "usb_cancel", "if (g_cancel)\n\t\t\treturn false;", ";"),
    ("a socket with a drive", "usb_no_network", "from = ask_drives(", "from = has_address() * 0 + ask_drives("),
    ("libcurl started with a drive", "usb_no_network", "from = ask_drives(", "from = curl_global_init(CURL_GLOBAL_DEFAULT) * 0 + ask_drives("),
    ("the network's options taken with a drive", "usb_usage", "if (!wrong && (o_source ? net : drives))", "if (0)"),
    ("a source taken by install", "usb_usage", "if (!wrong && o_source && (put || ", "if (!wrong && o_source && ("),
]


def run_case(name, helper, certs, top):
    """("ok", a note or None), ("bad", what was wrong) or ("not run", why)"""
    tmp = tempfile.mkdtemp(prefix=name + "-", dir=top)
    r = Run(helper, certs, tmp)
    try:
        note = CASES[name](r)
        return ("not run", note[9:]) if note and note.startswith("not run: ") else ("ok", note)
    except (AssertionError, subprocess.TimeoutExpired) as e:
        return "bad", str(e) or repr(e)
    finally:
        for s in r.servers:
            s.close()


def run_mutant(m, source, certs, top):
    """as run_case, of the control: "ok" when its case ran and failed"""
    what, case, old, new = m
    text = open(source).read()
    if text.count(old) != 1:
        return "bad", f"its text is there {text.count(old)} times, not once"
    d = tempfile.mkdtemp(prefix="mutant-", dir=top)
    src = os.path.join(d, "m.c")
    with open(src, "w") as f:
        f.write(text.replace(old, new))
    b = subprocess.run(f"{os.environ.get('CC', 'gcc')} -std=gnu11 -w -I{os.path.dirname(os.path.abspath(source))} -o {d}/m {src} "
                       "$(pkg-config --libs libcurl libcrypto)", shell=True, capture_output=True, text=True)
    if b.returncode:
        return "bad", "it does not build: " + b.stderr
    how, note = run_case(case, f"{d}/m", certs, top)
    if how == "not run":
        return how, f"case {case}: {note}"
    return ("ok", f"case {case} fails, as it must") if how == "bad" else ("bad", f"case {case} does not see it")


def main():
    a = argparse.ArgumentParser()
    a.add_argument("--helper", default="./ariel-system-update")
    a.add_argument("--certs", default="./update_certs")
    a.add_argument("--source", default="ariel_system_update.c")
    a.add_argument("--no-mutants", action="store_true")
    a.add_argument("--only", default="", help="the cases whose name starts so, and their controls")
    a = a.parse_args()
    start, count = time.monotonic(), {"ok": 0, "bad": 0, "not run": 0}
    with tempfile.TemporaryDirectory(prefix="ariel-update-") as top, cf.ThreadPoolExecutor(12) as pool:
        subprocess.run([os.path.abspath(a.certs), top], check=True)
        subprocess.run([*os.environ.get("CC", "gcc").split(), "-w", "-shared", "-fPIC", "-xc", "-", "-o", top + "/shim.so"],
                       input=SHIM, text=True, check=True)
        cases = {n: pool.submit(run_case, n, os.path.abspath(a.helper), top, top) for n in CASES if n.startswith(a.only)}
        muts = [] if a.no_mutants else [(m, pool.submit(run_mutant, m, a.source, top, top)) for m in MUTANTS if m[1].startswith(a.only)]
        for n, f in [*cases.items(), *((f"control, {m[0]}", f) for m, f in muts)]:
            how, note = f.result()
            count[how] += 1
            print(f"[{how}] {n}" + (f": {note}" if note else ""))
    print(f"system_update_test: {len(cases)} cases, {len(muts)} controls: {count['ok']} passed, {count['bad']} failed, "
          f"{count['not run']} not run, {time.monotonic() - start:.0f} s")
    return count["bad"] != 0


if __name__ == "__main__":
    sys.exit(main())

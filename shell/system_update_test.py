#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - ariel-system-update against local HTTPS servers (sdk/PROPOSAL-system-update.md, step 4).

    python3 -I system_update_test.py [--helper P] [--certs P] [--source F] [--no-mutants]    (from shell/)

Every server is on 127.0.0.1, at a port the kernel picks, with certificates update_certs makes at the
start under a CA of the test; the helper is pointed there by its test options. Nothing leaves the
machine but one name lookup, of "ariel-update.invalid" (a name that never exists, RFC 6761 6.4),
which passes with or without a network; the case with no way to a host makes a network namespace of
its own. The cases are independent (their own servers and folders)
and run in parallel. Each judges the end line, the exit code, that the output is the protocol's, and
what the download folder holds.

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
import struct
import subprocess
import sys
import tempfile
import threading
import time

LATEST = "/latest/download/arielos-update.txt"
EFI = b"MZ" + bytes((i * 7 + i // 251) & 255 for i in range(300_000))
STATUS = ("update none min-version data-version ready network resolve server http certificate clock redirect "
          "manifest size hash not-efi room busy version cancelled io usage").split()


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
        kinds = r"state (checking|downloading)|update \S+ \d+|progress \d+ \d+"
        assert all(re.fullmatch(kinds, l) for l in lines[1:-1]), "a line that is not the protocol's: " + out
        assert lines[-1].startswith("end ") and out.endswith("\n"), "no end line: " + out
        status = lines[-1].split()[1]
        assert status in STATUS, "an unknown status: " + lines[-1]
        want = 2 if status == "usage" else 0 if status == "ready" or \
            (op == "check" and status in STATUS[:4]) else 1
        assert code == want, f"exit {code} with {lines[-1]}"
        return lines[-1][4:]

    def want(self, got, *starts):
        assert any(got == s or got.startswith(s + " ") for s in starts), f"got '{got}', not {' or '.join(starts)}"
        return got

    def empty(self):
        left = os.listdir(self.dir) if os.path.isdir(self.dir) else []
        assert not left, f"left in the folder: {left}"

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
    for n in ("arielos-0.1.1.efi", "arielos-0.1.2.efi.part", "mine.txt"):
        open(os.path.join(r.dir, n), "w").close()
    path = os.path.join(r.dir, "arielos-0.1.2.efi")
    assert r.run("download", s) == f"ready 0.1.2 {len(EFI)} {path}"
    assert sorted(os.listdir(r.dir)) == ["arielos-0.1.2.efi", "mine.txt"], os.listdir(r.dir)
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


def started(r, s):
    p = subprocess.Popen(r.args("download", s.url), stdout=subprocess.PIPE, text=True)
    out = ""
    while "progress 1" not in out:              # some bytes are in: 10000 or more
        l = p.stdout.readline()
        assert l, "it ended before the file came: " + out
        out += l
    assert os.listdir(r.dir) == ["arielos-0.1.2.efi.part"], os.listdir(r.dir)
    return p, out


def c_cancel(r):
    s = r.release(page=slow)
    for sig in (signal.SIGTERM, signal.SIGQUIT):
        p, out = started(r, s)
        p.send_signal(sig)
        r.want(r.judge(out + p.communicate(timeout=10)[0], p.returncode, "download"), "cancelled")
        r.empty()
    p, out = started(r, s)                      # the launcher gone: its end of the pipe closed
    p.stdout.close()
    assert p.wait(timeout=10) == 1
    r.empty()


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
    r.want(r.run("install", s), "usage")
    assert not s.seen
    r.version("one")
    r.want(r.run("check", s), "version")
    os.unlink(os.path.join(r.tmp, "version"))
    r.want(r.run("check", s), "version")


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
    ("the tag not compared", "tag", "if (o_tag && strcmp(o_tag, m->tag))", "if (0)"),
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
    a = a.parse_args()
    start, count = time.monotonic(), {"ok": 0, "bad": 0, "not run": 0}
    with tempfile.TemporaryDirectory(prefix="ariel-update-") as top, cf.ThreadPoolExecutor(12) as pool:
        subprocess.run([os.path.abspath(a.certs), top], check=True)
        cases = {n: pool.submit(run_case, n, os.path.abspath(a.helper), top, top) for n in CASES}
        muts = [] if a.no_mutants else [(m, pool.submit(run_mutant, m, a.source, top, top)) for m in MUTANTS]
        for n, f in [*cases.items(), *((f"control, {m[0]}", f) for m, f in muts)]:
            how, note = f.result()
            count[how] += 1
            print(f"[{how}] {n}" + (f": {note}" if note else ""))
    print(f"system_update_test: {len(cases)} cases, {len(muts)} controls: {count['ok']} passed, {count['bad']} failed, "
          f"{count['not run']} not run, {time.monotonic() - start:.0f} s")
    return count["bad"] != 0


if __name__ == "__main__":
    sys.exit(main())

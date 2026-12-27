#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""ArielOS - GitHub's release downloads, played on this machine for a test (os/image/update-screen-test.sh).

    python3 -I release-server.py SITE CERT PORT      CERT: a PEM file, the certificate then its key

Listens on 127.0.0.1 alone; nothing is fetched from anywhere. The paths are the real ones, with the two
redirects seen on 2026-12-26 (sdk/PROPOSAL-system-update.md, "GitHub"), each on the host that it has there:

    https://github.com/Wellinator/project-ariel/releases/latest/download/NAME
        302 to https://github.com/Wellinator/project-ariel/releases/download/TAG/NAME      TAG: the file SITE/latest
        302 to https://release-assets.githubusercontent.com/TAG/NAME                       (there: a longer path)
        200, the file SITE/TAG/NAME

Everything is read again at each request, so a test publishes by changing SITE. One line for each request on
stdout: the host, the path, the status. An error on a connection is a line too ("refused: ..."); a client that only goes away, as
curl does when it refuses the certificate, is not.
"""
import http.server
import os
import re
import ssl
import sys

REPO = "/Wellinator/project-ariel/releases"
ASSETS = "release-assets.githubusercontent.com"
site, cert, port = sys.argv[1], sys.argv[2], int(sys.argv[3])


def say(*words):
    print(*words, flush=True)


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    timeout = 120

    def do_GET(self):
        host, to, name = self.headers.get("Host", ""), None, None
        word = r"([A-Za-z0-9._-]+)"
        if host == "github.com" and (m := re.fullmatch(f"{REPO}/latest/download/{word}", self.path)):
            with open(os.path.join(site, "latest"), encoding="ascii") as f:
                to = f"https://github.com{REPO}/download/{f.read().strip()}/{m[1]}"
        elif host == "github.com" and (m := re.fullmatch(f"{REPO}/download/{word}/{word}", self.path)):
            to = f"https://{ASSETS}/{m[1]}/{m[2]}"
        elif host == ASSETS and (m := re.fullmatch(f"/{word}/{word}", self.path)):
            name = os.path.join(site, m[1], m[2])
        status = 302 if to else 200 if name and os.path.isfile(name) else 404
        say(host, self.path, status)
        self.send_response(status)
        if to:
            self.send_header("Location", to)
        self.send_header("Content-Length", str(os.path.getsize(name)) if status == 200 else "0")
        self.end_headers()
        if status == 200:
            with open(name, "rb") as f:
                while part := f.read(1 << 16):
                    self.wfile.write(part)

    def log_message(self, *a):
        pass


class Server(http.server.ThreadingHTTPServer):
    daemon_threads = True

    def handle_error(self, request, address):
        say("refused:", repr(sys.exc_info()[1]))


context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
context.load_cert_chain(cert)
server = Server(("127.0.0.1", port), Handler)
server.socket = context.wrap_socket(server.socket, server_side=True, do_handshake_on_connect=False)
say("listening", port)
server.serve_forever()
